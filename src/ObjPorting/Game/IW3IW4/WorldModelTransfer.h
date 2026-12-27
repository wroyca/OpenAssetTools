#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/ConversionContext.h"
#include "Porting/DependencyIdentity.h"
#include "Porting/NamespaceIsolation.h"
#include "Zone/Zone.h"

#include <expected>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    class PublicWorldNames
    {
    public:
        PublicWorldNames(const IW3::MapEnts* entities, const std::vector<const Zone*>& sourceZones);

        [[nodiscard]] bool Names(std::string_view assetName) const;
        [[nodiscard]] bool NamedByEntities(std::string_view assetName) const;
        [[nodiscard]] bool HasEntities() const;

    private:
        bool m_has_entities = false;
        std::set<std::string> m_entity_values;
        std::string m_scripts;
    };

    [[nodiscard]] std::vector<std::pair<std::string, std::string>> EntityKeyValues(std::string_view entityString);
    [[nodiscard]] const IW3::MapEnts* FindSourceMapEnts(const ConversionContext& conversion, const std::string& bspName);

    [[nodiscard]] const IW3::MapEnts* FindSourceMapEnts(const SourceScope& sourceScope, const std::string& bspName);
    [[nodiscard]] const PublicWorldNames& PublicNamesOf(const IdentityQuery& query, const std::string& bspName);

    [[nodiscard]] IsolationRule WorldModelIsolation();
    [[nodiscard]] IsolationRule MaterialIsolation();

    [[nodiscard]] DependencyIdentity WorldModelIdentity(std::string_view modelName, const PublicWorldNames& publicNames);
    [[nodiscard]] DependencyIdentity WorldEffectIdentity(std::string_view effectName, const PublicWorldNames& publicNames);
    [[nodiscard]] DependencyIdentity EntityWeaponIdentity(std::string_view weaponName, const PublicWorldNames& publicNames);
    [[nodiscard]] std::expected<std::string, std::string>
        PortNamedWithIdentity(ConversionContext& conversion, const DependencyIdentity& identity, asset_type_t sourceType, asset_type_t destinationType,
                              const std::string& name, GenericAssetRegistration& registration);

    [[nodiscard]] std::expected<IW4::XModel*, std::string>
        PortWorldModel(ConversionContext& conversion, const IW3::XModel* model, const PublicWorldNames& publicNames, GenericAssetRegistration& registration);
    [[nodiscard]] std::expected<std::string, std::string> PortWorldModelNamed(ConversionContext& conversion,
                                                                              const std::string& modelName,
                                                                              const PublicWorldNames& publicNames,
                                                                              GenericAssetRegistration& registration);
    [[nodiscard]] std::expected<std::string, std::string> PortEntityWeapon(ConversionContext& conversion,
                                                                           const std::string& weaponName,
                                                                           const PublicWorldNames& publicNames,
                                                                           GenericAssetRegistration& registration);
    [[nodiscard]] bool IsRewrittenEntityReference(std::string_view classname, std::string_view key);
    [[nodiscard]] std::expected<IW4::FxEffectDef*, std::string> PortWorldEffect(ConversionContext& conversion,
                                                                                const IW3::FxEffectDef* effect,
                                                                                const PublicWorldNames& publicNames,
                                                                                GenericAssetRegistration& registration);
} // namespace porting::iw3_iw4
