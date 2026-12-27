#include "AssetCreationContext.h"

#include "Pool/GlobalAssetPool.h"
#include "Utils/Logging/Log.h"

#include <cassert>
#include <format>

namespace
{
    std::string GetAssetSourceDescription(const Zone& targetZone, const XAssetInfoGeneric& assetInfo)
    {
        assert(assetInfo.m_zone != nullptr);

        if (assetInfo.m_zone == &targetZone)
            return "(src: disk)";

        return std::format("(src: {})", assetInfo.m_zone->m_name);
    }

    std::string ReservationName(const std::string& assetName)
    {
        auto name = XAssetInfoGeneric::NormalizeAssetName(assetName);
        if (!name.empty() && name[0] == ',')
            return XAssetInfoGeneric::NormalizeAssetName(name.substr(1));

        return name;
    }
} // namespace

IgnoredAssetLookup::IgnoredAssetLookup() = default;

IgnoredAssetLookup::IgnoredAssetLookup(const AssetList& assetList)
{
    m_ignored_asset_lookup.reserve(assetList.m_entries.size());
    for (const auto& asset : assetList.m_entries)
    {
        m_ignored_asset_lookup.emplace(asset.m_name, asset.m_type);
    }
}

bool IgnoredAssetLookup::IsAssetIgnored(const asset_type_t assetType, const std::string& name) const
{
    const auto entries = m_ignored_asset_lookup.equal_range(name);

    for (auto i = entries.first; i != entries.second; ++i)
    {
        if (i->second == assetType)
            return true;
    }

    return false;
}

GenericAssetRegistration::GenericAssetRegistration(const asset_type_t type, std::string name, void* asset)
    : m_type(type),
      m_name(std::move(name)),
      m_asset(asset)
{
}

void GenericAssetRegistration::AddDependency(XAssetInfoGeneric* dependency)
{
    if (m_dependency_lookup.emplace(dependency).second)
        m_dependencies.emplace_back(dependency);
}

void GenericAssetRegistration::AddScriptString(scr_string_t scriptString)
{
    m_used_script_strings.emplace(scriptString);
}

void GenericAssetRegistration::AddIndirectAssetReference(IndirectAssetReference indirectAssetReference)
{
    m_indirect_asset_references.emplace(std::move(indirectAssetReference));
}

std::unique_ptr<XAssetInfoGeneric> GenericAssetRegistration::CreateXAssetInfo()
{
    assert(m_asset);

    std::vector<XAssetInfoGeneric*> dependencies(std::move(m_dependencies));
    std::vector<scr_string_t> scriptStrings(m_used_script_strings.begin(), m_used_script_strings.end());
    std::vector<IndirectAssetReference> indirectAssetReferences(m_indirect_asset_references.begin(), m_indirect_asset_references.end());

    return std::make_unique<XAssetInfoGeneric>(
        m_type, std::move(m_name), m_asset, std::move(dependencies), std::move(scriptStrings), std::move(indirectAssetReferences));
}

AssetCreationContext::AssetCreationContext(Zone& zone, const AssetCreatorCollection* creators, const IgnoredAssetLookup* ignoredAssetLookup)
    : ZoneAssetCreationStateContainer(zone),
      m_zone(zone),
      m_game(*IGame::GetGameById(zone.m_game_id)),
      m_forced_asset_pools(std::make_unique<ZoneAssetPools>(zone, zone.m_priority)),
      m_creators(creators),
      m_ignored_asset_lookup(ignoredAssetLookup),
      m_forced_load_depth(0u)
{
    const auto subAssetTypeCount = IGame::GetGameById(zone.m_game_id)->GetSubAssetTypeCount();
    m_sub_asset_pools.resize(subAssetTypeCount);

    for (asset_type_t subAssetType = 0; subAssetType < subAssetTypeCount; subAssetType++)
        m_sub_asset_pools[subAssetType] = std::make_unique<AssetPool>();
}

XAssetInfoGeneric* AssetCreationContext::AddAssetGeneric(GenericAssetRegistration registration) const
{
    auto xAssetInfo = registration.CreateXAssetInfo();
    xAssetInfo->m_zone = &m_zone;

    const auto assetType = xAssetInfo->m_type;
    const auto* pAssetName = xAssetInfo->m_name.c_str();

    if (const auto* reservation = FindReservation(assetType, xAssetInfo->m_name); reservation && !reservation->m_creating)
    {
        con::error(R"(Cannot add asset of type "{}": "{}" is reserved for another creator)", *m_game.GetAssetTypeName(assetType), pAssetName);
        return nullptr;
    }

    XAssetInfoGeneric* addedAsset;
    if (m_forced_load_depth > 0)
        addedAsset = m_forced_asset_pools->AddAsset(std::move(xAssetInfo));
    else
        addedAsset = m_zone.m_pools.AddAsset(std::move(xAssetInfo));

    if (addedAsset == nullptr)
        con::error(R"(Failed to add asset of type "{}" to pool: "{}")", *IGame::GetGameById(m_zone.m_game_id)->GetAssetTypeName(assetType), pAssetName);

    return addedAsset;
}

XAssetInfoGeneric* AssetCreationContext::AddSubAssetGeneric(GenericAssetRegistration registration) const
{
    auto xAssetInfo = registration.CreateXAssetInfo();
    xAssetInfo->m_zone = &m_zone;

    const auto subAssetType = xAssetInfo->m_type;
    const auto* pAssetName = xAssetInfo->m_name.c_str();

    auto* addedAsset = m_sub_asset_pools[subAssetType]->AddAsset(std::move(xAssetInfo));

    if (addedAsset == nullptr)
        con::error(R"(Failed to add sub asset of type "{}" to pool: "{}")", *IGame::GetGameById(m_zone.m_game_id)->GetAssetTypeName(subAssetType), pAssetName);

    return addedAsset;
}

XAssetInfoGeneric* AssetCreationContext::LoadDefaultAssetDependency(const asset_type_t assetType, const std::string& assetName)
{
    const auto result = m_creators->CreateDefaultAsset(assetType, assetName, *this);
    if (result.HasTakenAction() && !result.HasFailed())
        return result.GetAssetInfo();

    con::error("Failed to create default asset of type {}", *IGame::GetGameById(m_zone.m_game_id)->GetAssetTypeName(assetType));

    return nullptr;
}

XAssetInfoGeneric* AssetCreationContext::LoadReferenceDependencyGeneric(const asset_type_t assetType, const std::string& assetName)
{
    if (auto* alreadyLoadedAsset = m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName))
        return alreadyLoadedAsset;

    if (auto* reservation = FindReservation(assetType, assetName))
        return CreateReservedAsset(*reservation, assetType, assetName);

    return LoadDefaultAssetDependency(assetType, std::format(",{}", assetName));
}

XAssetInfoGeneric* AssetCreationContext::LoadDependencyGeneric(const asset_type_t assetType, const std::string& assetName, const bool required)
{
    auto* alreadyLoadedAsset = m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName);
    if (alreadyLoadedAsset)
        return alreadyLoadedAsset;

    if (auto* reservation = FindReservation(assetType, assetName))
        return CreateReservedAsset(*reservation, assetType, assetName);

    if (m_forced_load_depth > 0)
    {
        alreadyLoadedAsset = m_forced_asset_pools->GetAssetOrAssetReference(assetType, assetName);
        if (alreadyLoadedAsset)
            return alreadyLoadedAsset;

        // If we are already force loading an asset we should not load its dependencies
        return LoadDefaultAssetDependency(assetType, std::format(",{}", assetName));
    }

    const auto assetTypeName = m_game.GetAssetTypeName(assetType).value_or("unknown");

    if (m_ignored_asset_lookup->IsAssetIgnored(assetType, assetName))
    {
        AddScriptStringsOfIgnoredAsset(assetType, assetName);
        return LoadDefaultAssetDependency(assetType, std::format(",{}", assetName));
    }

    const auto result = m_creators->CreateAsset(assetType, assetName, *this);
    if (result.HasTakenAction())
    {
        if (!result.HasFailed())
        {
            auto* assetInfo = result.GetAssetInfo();
            con::info(R"(Loaded {} "{}" {})", assetTypeName, assetName, GetAssetSourceDescription(m_zone, *assetInfo));
            return assetInfo;
        }

        con::error(R"(Could not load asset "{}" of type "{}")", assetName, assetTypeName);
    }
    else if (required)
    {
        con::error(R"(Missing asset "{}" of type "{}")", assetName, assetTypeName);
    }

    return nullptr;
}

void AssetCreationContext::LoadUnreferencedAssetGeneric(const asset_type_t assetType, const std::string& assetName)
{
    if (m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName))
        return;

    if (!FindReservation(assetType, assetName)
        && (m_ignored_asset_lookup->IsAssetIgnored(assetType, assetName)
            || GameGlobalAssetPools::GetGlobalPoolsForGame(m_zone.m_game_id)->GetAsset(assetType, assetName)))
        AddScriptStringsOfIgnoredAsset(assetType, assetName);
    else
        LoadDependencyGeneric(assetType, assetName);
}

void AssetCreationContext::AddScriptStringsOfIgnoredAsset(const asset_type_t assetType, const std::string& assetName)
{
    if (m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName) || FindReservation(assetType, assetName))
        return;

    if (m_ignored_assets_with_script_strings.emplace(assetType, assetName).second)
        m_creators->AddScriptStringsOfIgnoredAsset(assetType, assetName, *this);
}

XAssetInfoGeneric* AssetCreationContext::LoadSubAssetGeneric(const asset_type_t subAssetType, const std::string& assetName)
{
    assert(subAssetType < m_sub_asset_pools.size());
    auto* alreadyLoadedSubAsset = m_sub_asset_pools[subAssetType]->GetAsset(assetName);
    if (alreadyLoadedSubAsset)
        return alreadyLoadedSubAsset;

    const auto subAssetTypeName = m_game.GetSubAssetTypeName(subAssetType).value_or("unknown");

    const auto result = m_creators->CreateSubAsset(subAssetType, assetName, *this);
    if (result.HasTakenAction())
    {
        if (!result.HasFailed())
        {
            con::debug(R"(Loaded {} "{}")", subAssetTypeName, assetName);
            return result.GetAssetInfo();
        }

        con::error(R"(Could not load sub asset "{}" of type "{}")", assetName, subAssetTypeName);
    }
    else
    {
        con::error(R"(Missing sub asset "{}" of type "{}")", assetName, subAssetTypeName);
    }

    return nullptr;
}

IndirectAssetReference AssetCreationContext::LoadIndirectAssetReferenceGeneric(const asset_type_t assetType, const std::string& assetName)
{
    const auto* alreadyLoadedAsset = m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName);
    if (alreadyLoadedAsset)
        return IndirectAssetReference(assetType, assetName);

    if (auto* reservation = FindReservation(assetType, assetName))
    {
        CreateReservedAsset(*reservation, assetType, assetName);
        return IndirectAssetReference(assetType, assetName);
    }

    if (m_ignored_asset_lookup->IsAssetIgnored(assetType, assetName))
    {
        AddScriptStringsOfIgnoredAsset(assetType, assetName);
        return IndirectAssetReference(assetType, assetName);
    }

    if (GameGlobalAssetPools::GetGlobalPoolsForGame(m_zone.m_game_id)->GetAsset(assetType, assetName))
    {
        AddScriptStringsOfIgnoredAsset(assetType, assetName);
        return IndirectAssetReference(assetType, assetName);
    }

    const auto assetTypeName = m_game.GetAssetTypeName(assetType).value_or("unknown");
    const auto result = m_creators->CreateAsset(assetType, assetName, *this);
    if (result.HasTakenAction() && !result.HasFailed())
    {
        auto* assetInfo = result.GetAssetInfo();
        con::info(R"(Loaded {} "{}" {})", assetTypeName, assetName, GetAssetSourceDescription(m_zone, *assetInfo));
    }
    else if (!result.HasTakenAction() && !result.HasFailed())
    {
        con::warn(R"(Could not load indirectly referenced asset "{}" of type "{}")", assetName, assetTypeName);
    }

    return IndirectAssetReference(assetType, assetName);
}

XAssetInfoGeneric* AssetCreationContext::ForceLoadDependencyGeneric(const asset_type_t assetType, const std::string& assetName)
{
    auto* alreadyLoadedAsset = m_zone.m_pools.GetAssetOrAssetReference(assetType, assetName);
    if (alreadyLoadedAsset && !alreadyLoadedAsset->IsReference())
        return alreadyLoadedAsset;
    alreadyLoadedAsset = m_forced_asset_pools->GetAssetOrAssetReference(assetType, assetName);
    if (alreadyLoadedAsset && !alreadyLoadedAsset->IsReference())
        return alreadyLoadedAsset;

    if (auto* reservation = FindReservation(assetType, assetName))
        return CreateReservedAsset(*reservation, assetType, assetName);

    auto result = AssetCreationResult::NoAction();
    if (m_ignored_asset_lookup->IsAssetIgnored(assetType, assetName))
    {
        // Load default asset to zone
        if (!LoadDefaultAssetDependency(assetType, std::format(",{}", assetName)))
            return nullptr;

        ++m_forced_load_depth;

        result = m_creators->CreateAsset(assetType, assetName, *this);

        assert(m_forced_load_depth > 0);
        --m_forced_load_depth;
    }
    else
        result = m_creators->CreateAsset(assetType, assetName, *this);

    const auto assetTypeName = m_game.GetAssetTypeName(assetType).value_or("unknown");

    if (result.HasTakenAction())
    {
        if (!result.HasFailed())
        {
            auto* assetInfo = result.GetAssetInfo();
            con::info(R"(Loaded {} "{}" {})", assetTypeName, assetName, GetAssetSourceDescription(m_zone, *assetInfo));
            return assetInfo;
        }

        con::error(R"(Could not load asset "{}" of type "{}")", assetName, assetTypeName);
    }
    else
    {
        con::error(R"(Missing asset "{}" of type "{}")", assetName, assetTypeName);
    }

    return nullptr;
}

AssetReservationResult AssetCreationContext::ReserveAsset(const asset_type_t assetType, const std::string& assetName, IAssetCreator& creator)
{
    const auto name = ReservationName(assetName);

    if (m_zone.m_pools.GetAssetOrAssetReference(assetType, name) || m_forced_asset_pools->GetAssetOrAssetReference(assetType, name))
        return AssetReservationResult::ALREADY_EXISTS;

    if (m_ignored_asset_lookup->IsAssetIgnored(assetType, name))
        return AssetReservationResult::IGNORED;

    const auto [_, inserted] = m_reservations.try_emplace(std::make_pair(assetType, name),
                                                          AssetReservation{
                                                              .m_creator = &creator,
                                                              .m_creating = false,
                                                          });

    return inserted ? AssetReservationResult::RESERVED : AssetReservationResult::ALREADY_RESERVED;
}

AssetCreationContext::AssetReservation* AssetCreationContext::FindReservation(const asset_type_t assetType, const std::string& assetName)
{
    if (m_reservations.empty())
        return nullptr;

    const auto foundReservation = m_reservations.find(std::make_pair(assetType, ReservationName(assetName)));
    if (foundReservation == m_reservations.end())
        return nullptr;

    return &foundReservation->second;
}

const AssetCreationContext::AssetReservation* AssetCreationContext::FindReservation(const asset_type_t assetType, const std::string& assetName) const
{
    if (m_reservations.empty())
        return nullptr;

    const auto foundReservation = m_reservations.find(std::make_pair(assetType, ReservationName(assetName)));
    if (foundReservation == m_reservations.end())
        return nullptr;

    return &foundReservation->second;
}

XAssetInfoGeneric* AssetCreationContext::CreateReservedAsset(AssetReservation& reservation, const asset_type_t assetType, const std::string& assetName)
{
    const auto assetTypeName = m_game.GetAssetTypeName(assetType).value_or("unknown");
    const auto name = ReservationName(assetName);

    if (auto* existingAsset = m_zone.m_pools.GetAsset(assetType, name))
        return existingAsset;

    if (m_forced_load_depth > 0)
    {
        con::error(R"(Cannot create reserved asset "{}" of type "{}" while force loading)", name, assetTypeName);
        return nullptr;
    }

    if (reservation.m_creating)
    {
        con::error(R"(Reserved asset "{}" of type "{}" was requested while it is being created)", name, assetTypeName);
        return nullptr;
    }

    reservation.m_creating = true;
    const auto result = m_creators->CreateAssetWith(*reservation.m_creator, assetType, name, *this);
    reservation.m_creating = false;

    if (result.HasBeenSuccessful())
    {
        auto* assetInfo = result.GetAssetInfo();
        if (assetInfo != m_zone.m_pools.GetAsset(assetType, name))
        {
            con::error(R"(Creator of reserved asset "{}" of type "{}" did not add it to the zone)", name, assetTypeName);
            return nullptr;
        }

        con::info(R"(Loaded {} "{}" {})", assetTypeName, name, GetAssetSourceDescription(m_zone, *assetInfo));
        return assetInfo;
    }

    if (result.HasTakenAction())
        con::error(R"(Could not load asset "{}" of type "{}")", name, assetTypeName);
    else
        con::error(R"(Reserved asset "{}" of type "{}" was not created by its creator)", name, assetTypeName);

    return nullptr;
}
