#include "GeneratedResources.h"

#include "Utils/StringUtils.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <ranges>
#include <sstream>

std::string GeneratedResources::NormalizePath(const std::string& path)
{
    auto normalized = path;
    std::ranges::replace(normalized, '\\', '/');
    std::ranges::replace(normalized, ':', '/');
    utils::MakeStringLowerCase(normalized);
    return normalized;
}

std::optional<std::string> GeneratedResources::Add(const std::string& path, std::vector<std::uint8_t> data)
{
    auto key = NormalizePath(path);
    if (const auto existing = m_resources.find(key); existing != m_resources.end())
    {
        if (existing->second.m_data == data)
            return std::nullopt;

        return std::format(R"(the generated resource "{}" already holds other data)", existing->second.m_path);
    }

    auto storedPath = path;
    std::ranges::replace(storedPath, '\\', '/');
    m_resources.emplace(std::move(key), Resource{.m_path = std::move(storedPath), .m_data = std::move(data)});
    return std::nullopt;
}

const std::vector<std::uint8_t>* GeneratedResources::Get(const std::string& path) const
{
    const auto resource = m_resources.find(NormalizePath(path));
    if (resource == m_resources.end())
        return nullptr;

    return &resource->second.m_data;
}

std::vector<std::string> GeneratedResources::GetPaths() const
{
    std::vector<std::string> paths;
    paths.reserve(m_resources.size());
    for (const auto& resource : m_resources | std::views::values)
        paths.emplace_back(resource.m_path);

    return paths;
}

SearchPathOpenFile GeneratedResources::Open(const std::string& fileName)
{
    const auto* data = Get(fileName);
    if (!data)
        return {};

    return {std::make_unique<std::istringstream>(std::string(data->begin(), data->end())), static_cast<int64_t>(data->size())};
}

const std::string& GeneratedResources::GetPath()
{
    static const std::string NAME = "GeneratedResources";
    return NAME;
}

void GeneratedResources::Find(const SearchPathSearchOptions& options, const std::function<void(const std::string&)>& callback)
{
    if (options.m_disk_files_only)
        return;

    for (const auto& resource : m_resources | std::views::values)
    {
        const std::filesystem::path path(resource.m_path);
        if (!options.m_should_include_subdirectories && path.has_parent_path())
            continue;
        if (options.m_filter_extensions && options.m_extension != path.extension().string())
            continue;

        callback(resource.m_path);
    }
}
