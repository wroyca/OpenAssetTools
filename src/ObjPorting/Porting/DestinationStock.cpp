#include "DestinationStock.h"

#include "Asset/GeneratedResources.h"

#include <algorithm>

using namespace porting;

DestinationStock::DestinationStock(std::vector<const Zone*> zones, ISearchPath* resources, std::optional<std::vector<const Zone*>> namespaceZones)
    : m_zones(std::move(zones)),
      m_namespace_zones(namespaceZones ? std::move(*namespaceZones) : m_zones),
      m_resources(resources),
      m_resource_names(std::make_shared<std::optional<std::unordered_map<std::string, std::string>>>())
{
}

const std::vector<const Zone*>& DestinationStock::GetZones() const
{
    return m_zones;
}

const std::vector<const Zone*>& DestinationStock::GetNamespaceZones() const
{
    return m_namespace_zones;
}

bool DestinationStock::Contains(const Zone& zone) const
{
    return std::ranges::find(m_zones, &zone) != m_zones.end();
}

bool DestinationStock::IsSameStock(const DestinationStock& other) const
{
    return m_zones == other.m_zones && m_namespace_zones == other.m_namespace_zones && m_resources == other.m_resources
           && m_capabilities == other.m_capabilities;
}

const XAssetInfoGeneric* DestinationStock::Find(const asset_type_t assetType, const std::string& assetName) const
{
    for (const auto* zone : m_zones)
    {
        const auto* asset = zone->m_pools.GetAsset(assetType, assetName);
        if (asset && !asset->IsReference())
            return asset;
    }

    return nullptr;
}

std::vector<const XAssetInfoGeneric*> DestinationStock::FindAll(const asset_type_t assetType, const std::string& assetName) const
{
    std::vector<const XAssetInfoGeneric*> assets;
    for (const auto* zone : m_zones)
    {
        const auto* asset = zone->m_pools.GetAsset(assetType, assetName);
        if (asset && !asset->IsReference())
            assets.emplace_back(asset);
    }

    return assets;
}

std::vector<const XAssetInfoGeneric*> DestinationStock::FindInNamespace(const asset_type_t assetType, const std::string& assetName) const
{
    std::vector<const XAssetInfoGeneric*> assets;
    for (const auto* zone : m_namespace_zones)
    {
        const auto* asset = zone->m_pools.GetAsset(assetType, assetName);
        if (asset && !asset->IsReference())
            assets.emplace_back(asset);
    }

    return assets;
}

ISearchPath* DestinationStock::GetResources() const
{
    return m_resources;
}

std::optional<std::vector<std::uint8_t>> DestinationStock::ReadResource(const std::string& path) const
{
    if (!m_resources)
        return std::nullopt;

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
    if (name == names->end())
        return std::nullopt;

    const auto file = m_resources->Open(name->second);
    if (!file.IsOpen() || file.m_length < 0)
        return std::nullopt;

    std::vector<std::uint8_t> data(static_cast<std::size_t>(file.m_length));
    file.m_stream->read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<std::size_t>(file.m_stream->gcount()));
    return data;
}

DestinationStock DestinationStock::WithCapabilities(std::vector<RuntimeCapability> capabilities) const
{
    auto stock = *this;
    stock.m_capabilities = std::move(capabilities);
    return stock;
}

bool DestinationStock::HasCapability(const RuntimeCapability capability) const
{
    return std::ranges::find(m_capabilities, capability) != m_capabilities.end();
}

const std::vector<RuntimeCapability>& DestinationStock::GetCapabilities() const
{
    return m_capabilities;
}
