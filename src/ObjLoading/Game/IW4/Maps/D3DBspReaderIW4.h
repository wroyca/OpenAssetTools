#pragma once

#include "Game/IW4/Maps/D3DBspCommonIW4.h"
#include "SearchPath/ISearchPath.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace IW4::d3dbsp
{
    enum class LoadStatus
    {
        Loaded,
        NotFound,
        Invalid,
    };

    struct Lump
    {
        LumpType id;
        std::vector<std::byte> data;
    };

    class File
    {
    public:
        explicit File(std::string fileName);

        [[nodiscard]] const Lump* GetLump(LumpType id) const;

        std::string m_file_name;
        std::vector<Lump> m_lumps;
    };

    struct LoadResult
    {
        LoadStatus status = LoadStatus::NotFound;
        std::unique_ptr<File> file;
        std::string message;
    };

    [[nodiscard]] LoadResult LoadFromSearchPath(const std::string& assetName, ISearchPath& searchPath);
} // namespace IW4::d3dbsp
