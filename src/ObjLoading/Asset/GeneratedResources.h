#pragma once

#include "Asset/IZoneAssetCreationState.h"
#include "SearchPath/ISearchPath.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

class GeneratedResources final : public IZoneAssetCreationState, public ISearchPath
{
public:
    static std::string NormalizePath(const std::string& path);

    std::optional<std::string> Add(const std::string& path, std::vector<std::uint8_t> data);

    [[nodiscard]] const std::vector<std::uint8_t>* Get(const std::string& path) const;
    [[nodiscard]] std::vector<std::string> GetPaths() const;

    SearchPathOpenFile Open(const std::string& fileName) override;
    const std::string& GetPath() override;
    void Find(const SearchPathSearchOptions& options, const std::function<void(const std::string&)>& callback) override;

private:
    struct Resource
    {
        std::string m_path;
        std::vector<std::uint8_t> m_data;
    };

    std::map<std::string, Resource> m_resources;
};
