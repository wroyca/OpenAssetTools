#include "MockSearchPath.h"

#include <filesystem>
#include <ranges>
#include <sstream>

void MockSearchPath::AddFileData(std::string fileName, std::string fileData)
{
    m_file_data_map.emplace(std::make_pair(std::move(fileName), std::move(fileData)));
}

SearchPathOpenFile MockSearchPath::Open(const std::string& fileName)
{
    const auto foundFileData = m_file_data_map.find(fileName);

    if (foundFileData == m_file_data_map.end())
        return {};

    return {std::make_unique<std::istringstream>(foundFileData->second), static_cast<int64_t>(foundFileData->second.size())};
}

const std::string& MockSearchPath::GetPath()
{
    const static std::string NAME = "MockFiles";
    return NAME;
}

void MockSearchPath::Find(const SearchPathSearchOptions& options, const std::function<void(const std::string&)>& callback)
{
    if (options.m_disk_files_only)
        return;

    for (const auto& fileName : m_file_data_map | std::views::keys)
    {
        const std::filesystem::path path(fileName);
        if (!options.m_should_include_subdirectories && path.has_parent_path())
            continue;
        if (options.m_filter_extensions && options.m_extension != path.extension().string())
            continue;
        if (!fileName.starts_with(options.m_prefix))
            continue;

        callback(fileName);
    }
}
