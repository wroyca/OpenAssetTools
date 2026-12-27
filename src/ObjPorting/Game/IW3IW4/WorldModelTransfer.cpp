#include "WorldModelTransfer.h"

#include "EntityString.h"
#include "Naming.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        std::string_view StripReferenceMarker(const std::string_view name)
        {
            return name.starts_with(',') ? name.substr(1) : name;
        }
    } // namespace

    std::vector<std::pair<std::string, std::string>> EntityKeyValues(const std::string_view entityString)
    {
        std::vector<std::string> tokens;
        for (std::size_t i = 0; i < entityString.size();)
        {
            if (entityString[i] != '"')
            {
                i++;
                continue;
            }

            const auto end = entityString.find('"', i + 1u);
            if (end == std::string_view::npos)
                break;
            tokens.emplace_back(entityString.substr(i + 1u, end - i - 1u));
            i = end + 1u;
        }

        std::vector<std::pair<std::string, std::string>> pairs;
        for (std::size_t i = 0; i + 1u < tokens.size(); i += 2u)
            pairs.emplace_back(std::move(tokens[i]), std::move(tokens[i + 1u]));
        return pairs;
    }

    PublicWorldNames::PublicWorldNames(const IW3::MapEnts* entities, const std::vector<const Zone*>& sourceZones)
    {
        if (entities && entities->entityString && entities->numEntityChars > 0)
        {
            m_has_entities = true;
            const std::string_view text(entities->entityString, static_cast<std::size_t>(entities->numEntityChars));
            if (const auto parsed = ParseEntityString(text))
            {
                for (const auto& entity : *parsed)
                {
                    const auto classname = entity.Classname();
                    for (const auto& [key, value] : entity.m_properties)
                    {
                        if (!value.empty() && !IsRewrittenEntityReference(classname, key))
                            m_entity_values.emplace(XAssetInfoGeneric::NormalizeAssetName(value));
                    }
                }
            }
            else
            {
                for (auto& [key, value] : EntityKeyValues(text))
                {
                    if (!value.empty())
                        m_entity_values.emplace(XAssetInfoGeneric::NormalizeAssetName(value));
                }
            }
        }

        const auto mapZone = [entities](const Zone& zone)
        {
            if (!entities || !entities->name)
                return true;
            const auto* asset = zone.m_pools.GetAsset<IW3::AssetMapEnts>(entities->name);
            return asset && !asset->IsReference();
        };
        for (const auto* zone : sourceZones)
        {
            if (!mapZone(*zone))
                continue;
            for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetRawFile>())
            {
                const auto* file = asset->Asset();
                if (asset->IsReference() || !file->buffer || file->len <= 0)
                    continue;
                m_scripts.append(file->buffer, static_cast<std::size_t>(file->len));
                m_scripts.push_back('\n');
            }
        }
        std::ranges::transform(m_scripts,
                               m_scripts.begin(),
                               [](const char c)
                               {
                                   return c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                               });
    }

    bool PublicWorldNames::Names(const std::string_view assetName) const
    {
        const auto name = XAssetInfoGeneric::NormalizeAssetName(std::string(StripReferenceMarker(assetName)));
        return m_entity_values.contains(name) || m_scripts.find(std::format("\"{}\"", name)) != std::string::npos;
    }

    bool PublicWorldNames::NamedByEntities(const std::string_view assetName) const
    {
        return m_entity_values.contains(XAssetInfoGeneric::NormalizeAssetName(std::string(StripReferenceMarker(assetName))));
    }

    bool PublicWorldNames::HasEntities() const
    {
        return m_has_entities;
    }

    const IW3::MapEnts* FindSourceMapEnts(const ConversionContext& conversion, const std::string& bspName)
    {
        const auto* asset = conversion.SourceLookup()(IW3::ASSET_TYPE_MAP_ENTS, bspName);
        if (!asset || asset->IsReference())
            return nullptr;
        return static_cast<const IW3::MapEnts*>(asset->m_ptr);
    }

    const IW3::MapEnts* FindSourceMapEnts(const SourceScope& sourceScope, const std::string& bspName)
    {
        const auto* asset = sourceScope.Resolve(IW3::ASSET_TYPE_MAP_ENTS, bspName);
        if (!asset || asset->IsReference())
            return nullptr;
        return static_cast<const IW3::MapEnts*>(asset->m_ptr);
    }

    const PublicWorldNames& PublicNamesOf(const IdentityQuery& query, const std::string& bspName)
    {
        return query.Cached<PublicWorldNames>(std::format("public world names {}", XAssetInfoGeneric::NormalizeAssetName(bspName)),
                                              [&query, &bspName]
                                              {
                                                  return PublicWorldNames(FindSourceMapEnts(query.GetSourceScope(), bspName), query.GetSourceScope().GetZones());
                                              });
    }

    IsolationRule WorldModelIsolation()
    {
        return IsolationOf(ModelNaming());
    }

    IsolationRule MaterialIsolation()
    {
        return IsolationOf(MaterialNaming());
    }

    DependencyIdentity WorldModelIdentity(const std::string_view modelName, const PublicWorldNames& publicNames)
    {
        return publicNames.Names(modelName) ? PublicRequired() : Isolated(ModelNaming());
    }

    DependencyIdentity WorldEffectIdentity(const std::string_view effectName, const PublicWorldNames& publicNames)
    {
        return publicNames.Names(effectName) ? PublicRequired() : PrivateGraph();
    }

    DependencyIdentity EntityWeaponIdentity(const std::string_view weaponName, const PublicWorldNames& publicNames)
    {
        return publicNames.Names(weaponName) ? PublicRequired() : PrivateGraph();
    }

    std::expected<std::string, std::string> PortNamedWithIdentity(ConversionContext& conversion,
                                                                  const DependencyIdentity& identity,
                                                                  const asset_type_t sourceType,
                                                                  const asset_type_t destinationType,
                                                                  const std::string& name,
                                                                  GenericAssetRegistration& registration)
    {
        switch (identity.m_kind)
        {
        case IdentityKind::ISOLATED:
            return conversion.PortIsolatedNamedDependency(sourceType, name, destinationType, IsolationOf(identity.m_naming), registration);
        case IdentityKind::PRIVATE_GRAPH:
            return conversion.PortPrivateNamedDependency(sourceType, name, destinationType, registration);
        case IdentityKind::DEPENDENCY:
            return conversion.PortNamedDependency(sourceType, name, destinationType, registration);
        case IdentityKind::PUBLIC_REQUIRED:
            return conversion.PortPublicNamedDependency(sourceType, name, destinationType, registration);
        default:
            return std::unexpected(std::format("a named reference has no conversion as {}", IdentityKindName(identity.m_kind)));
        }
    }

    std::expected<IW4::XModel*, std::string>
        PortWorldModel(ConversionContext& conversion, const IW3::XModel* model, const PublicWorldNames& publicNames, GenericAssetRegistration& registration)
    {
        if (!model)
            return std::unexpected("it has no model");
        if (!model->name)
            return std::unexpected("its model has no name");

        const auto identity = WorldModelIdentity(model->name, publicNames);
        if (identity.m_kind == IdentityKind::PUBLIC_REQUIRED)
            return conversion.PortPublicDependency(IW3::ASSET_TYPE_XMODEL, model, IW4::ASSET_TYPE_XMODEL, registration)
                .transform(
                    [](XAssetInfoGeneric* asset)
                    {
                        return asset ? static_cast<IW4::XModel*>(asset->m_ptr) : nullptr;
                    });
        return conversion.PortIsolatedDependency<IW3::AssetXModel, IW4::AssetXModel>(model, IsolationOf(identity.m_naming), registration);
    }

    bool IsRewrittenEntityReference(const std::string_view classname, const std::string_view key)
    {
        if (SameKey(key, "model") || SameKey(key, "weaponinfo"))
            return true;
        if (SameKey(key, "classname"))
            return classname.starts_with("weapon_");
        if (SameKey(key, "def"))
            return SameKey(classname, "light") || SameKey(classname, "light_spot") || SameKey(classname, "light_omni");
        return false;
    }

    std::expected<std::string, std::string> PortWorldModelNamed(ConversionContext& conversion,
                                                                const std::string& modelName,
                                                                const PublicWorldNames& publicNames,
                                                                GenericAssetRegistration& registration)
    {
        return PortNamedWithIdentity(conversion, WorldModelIdentity(modelName, publicNames), IW3::ASSET_TYPE_XMODEL, IW4::ASSET_TYPE_XMODEL, modelName, registration);
    }

    std::expected<std::string, std::string> PortEntityWeapon(ConversionContext& conversion,
                                                             const std::string& weaponName,
                                                             const PublicWorldNames& publicNames,
                                                             GenericAssetRegistration& registration)
    {
        return PortNamedWithIdentity(conversion, EntityWeaponIdentity(weaponName, publicNames), IW3::ASSET_TYPE_WEAPON, IW4::ASSET_TYPE_WEAPON, weaponName, registration);
    }

    std::expected<IW4::FxEffectDef*, std::string> PortWorldEffect(ConversionContext& conversion,
                                                                  const IW3::FxEffectDef* effect,
                                                                  const PublicWorldNames& publicNames,
                                                                  GenericAssetRegistration& registration)
    {
        if (!effect)
            return nullptr;
        if (!effect->name)
            return std::unexpected("its effect has no name");

        if (WorldEffectIdentity(effect->name, publicNames).m_kind == IdentityKind::PUBLIC_REQUIRED)
            return conversion.PortPublicDependency(IW3::ASSET_TYPE_FX, effect, IW4::ASSET_TYPE_FX, registration)
                .transform(
                    [](XAssetInfoGeneric* asset)
                    {
                        return asset ? static_cast<IW4::FxEffectDef*>(asset->m_ptr) : nullptr;
                    });
        return conversion.PortPrivateDependency<IW3::AssetFx, IW4::AssetFx>(effect, registration);
    }
} // namespace porting::iw3_iw4
