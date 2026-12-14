#include "OatTestPaths.h"

#include <cstdlib>
#include <filesystem>

namespace fs = std::filesystem;

namespace
{
    fs::path TempRoot()
    {
        if (const auto* root = std::getenv("OAT_TEST_TMP_DIR"); root && root[0])
            return fs::path(root);

        return fs::current_path() / "build" / ".tmp";
    }
} // namespace

namespace oat::paths
{
    std::filesystem::path GetSourceDirectory()
    {
        return fs::current_path() / "src";
    }

    std::filesystem::path GetTestDirectory()
    {
        return fs::current_path() / "test";
    }

    std::filesystem::path GetTempRoot()
    {
        return TempRoot();
    }

    std::filesystem::path GetTempDirectory()
    {
        auto result = TempRoot();
        if (!fs::is_directory(result))
            fs::create_directories(result);

        return result;
    }

    std::filesystem::path GetTempDirectory(const std::string& subDir)
    {
        auto result = TempRoot() / subDir;
        if (!fs::is_directory(result))
            fs::create_directories(result);

        return result;
    }
} // namespace oat::paths
