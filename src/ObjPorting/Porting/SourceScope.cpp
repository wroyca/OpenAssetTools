#include "SourceScope.h"

#include "Asset/GeneratedResources.h"
#include "Game/IW3/IW3.h"
#include "NamespaceIsolation.h"

#include <algorithm>
#include <cassert>
#include <format>

using namespace porting;

SourceScope::SourceScope(const Zone& primaryZone, std::vector<const Zone*> dependencyZones, ISearchPath* resources)
    : m_resources(resources),
      m_resource_names(std::make_shared<std::optional<std::unordered_map<std::string, std::string>>>())
{
    m_zones.reserve(dependencyZones.size() + 1u);
    m_zones.emplace_back(&primaryZone);

    for (const auto* dependencyZone : dependencyZones)
    {
        assert(dependencyZone && dependencyZone->m_game_id == primaryZone.m_game_id);
        if (!Contains(*dependencyZone))
            m_zones.emplace_back(dependencyZone);
    }
}

GameId SourceScope::GetGame() const
{
    return m_zones.front()->m_game_id;
}

const Zone& SourceScope::GetPrimaryZone() const
{
    return *m_zones.front();
}

const std::vector<const Zone*>& SourceScope::GetZones() const
{
    return m_zones;
}

bool SourceScope::Contains(const Zone& zone) const
{
    return std::ranges::find(m_zones, &zone) != m_zones.end();
}

ISearchPath* SourceScope::GetResources() const
{
    return m_resources;
}

bool SourceScope::IsSameScope(const SourceScope& other) const
{
    return m_zones == other.m_zones && m_resources == other.m_resources && m_engine_defaults == other.m_engine_defaults;
}

SourceScope SourceScope::WithEngineDefaults() const
{
    auto scope = *this;
    scope.m_engine_defaults = true;
    return scope;
}

bool SourceScope::ResolvesEngineDefaults() const
{
    return m_engine_defaults;
}

namespace
{
    const char* EngineDefaultAssetName(const GameId game, const asset_type_t assetType)
    {
        if (game == GameId::IW3 && assetType == IW3::ASSET_TYPE_SOUND)
            return "null";
        return nullptr;
    }
} // namespace

std::string SourceScope::FindResourceName(const std::string& path) const
{
    auto& names = *m_resource_names;
    if (!names)
    {
        names.emplace();
        m_resources->Find(SearchPathSearchOptions().IncludeSubdirectories(true),
                          [&names](const std::string& name)
                          {
                              names->emplace(GeneratedResources::NormalizePath(name), name);
                          });
    }

    const auto name = names->find(GeneratedResources::NormalizePath(path));
    return name != names->end() ? name->second : path;
}

std::expected<std::vector<std::uint8_t>, std::string> SourceScope::ReadResource(const std::string& path) const
{
    if (!m_resources)
        return std::unexpected(std::format(R"("{}" is needed, but the source scope has no resources)", path));

    const auto file = m_resources->Open(FindResourceName(path));
    if (!file.IsOpen())
        return std::unexpected(std::format(R"("{}" is not among the resources of the source scope)", path));

    if (file.m_length < 0)
        return std::unexpected(std::format(R"("{}" of the source resources has no known size)", path));

    std::vector<std::uint8_t> data(static_cast<size_t>(file.m_length));
    file.m_stream->read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (file.m_stream->gcount() != static_cast<std::streamsize>(data.size()))
        return std::unexpected(std::format(R"("{}" of the source resources could not be read)", path));

    return data;
}

const XAssetInfoGeneric* SourceScope::ResolveInZones(const asset_type_t assetType, const std::string& assetName) const
{
    const auto name = XAssetInfoGeneric::NormalizeAssetName(assetName);
    if (!name.empty() && name[0] == ',')
        return ResolveInZones(assetType, name.substr(1));

    for (const auto* zone : m_zones)
    {
        const auto* asset = zone->m_pools.GetAsset(assetType, name);
        if (asset && !asset->IsReference())
            return asset;
    }

    return nullptr;
}

const XAssetInfoGeneric* SourceScope::Resolve(const asset_type_t assetType, const std::string& assetName) const
{
    if (const auto* asset = ResolveInZones(assetType, assetName))
        return asset;

    if (!m_engine_defaults)
        return nullptr;
    const auto* defaultName = EngineDefaultAssetName(GetGame(), assetType);
    if (!defaultName)
        return nullptr;
    return ResolveInZones(assetType, defaultName);
}

const XAssetInfoGeneric* SourceScope::Resolve(const XAssetInfoGeneric& asset) const
{
    if (!asset.m_zone || !Contains(*asset.m_zone))
        return nullptr;

    if (!asset.IsReference())
        return &asset;

    return Resolve(asset.m_type, asset.m_name);
}

std::vector<const XAssetInfoGeneric*> SourceScope::Definitions(const asset_type_t assetType, const std::string& assetName) const
{
    auto name = XAssetInfoGeneric::NormalizeAssetName(assetName);
    if (!name.empty() && name[0] == ',')
        name = name.substr(1);

    std::vector<const XAssetInfoGeneric*> definitions;
    for (const auto* zone : m_zones)
    {
        const auto* asset = zone->m_pools.GetAsset(assetType, name);
        if (asset && !asset->IsReference())
            definitions.emplace_back(asset);
    }
    return definitions;
}

std::optional<std::string> SourceScope::FindAmbiguity(const asset_type_t assetType, const std::string& assetName) const
{
    const auto definitions = Definitions(assetType, assetName);
    if (definitions.size() < 2u || definitions.front()->m_zone == m_zones.front())
        return std::nullopt;

    for (auto i = 1uz; i < definitions.size(); i++)
    {
        if (definitions[i]->m_ptr != definitions.front()->m_ptr && !HaveEquivalentSourceContents(*definitions.front(), *definitions[i]))
            return std::format(R"(zones "{}" and "{}" of the source scope both define it, the primary zone doesn't, and their definitions are not shown to be the same)",
                               definitions.front()->m_zone->m_name,
                               definitions[i]->m_zone->m_name);
    }
    return std::nullopt;
}

bool SourceScope::HasResource(const std::string& path) const
{
    if (!m_resources)
        return false;

    const auto file = m_resources->Open(FindResourceName(path));
    return file.IsOpen();
}
