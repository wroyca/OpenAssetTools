#pragma once

#include "Zone/Zone.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace IW5
{
    struct LocalizeFile
    {
        std::string m_name;
        std::vector<const XAssetInfoGeneric*> m_entries;
    };

    std::vector<LocalizeFile> GetLocalizeFiles(const Zone& zone);
    std::unordered_map<const XAssetInfoGeneric*, std::string> GetLocalizeFileNames(const Zone& zone);
} // namespace IW5
