#include "LocalizeFilesIW5.h"

#include "Game/IW5/IW5.h"
#include "Utils/StringUtils.h"

#include <format>
#include <unordered_set>

using namespace IW5;

namespace
{
    std::vector<std::string> SplitKey(const std::string& key)
    {
        std::vector<std::string> segments;
        auto start = 0uz;
        for (auto end = key.find('_'); end != std::string::npos; end = key.find('_', start))
        {
            segments.emplace_back(key.substr(start, end - start));
            start = end + 1u;
        }
        segments.emplace_back(key.substr(start));

        return segments;
    }

    std::string JoinSegments(const std::vector<std::string>& segments, const size_t count)
    {
        std::string name;
        for (auto index = 0uz; index < count; index++)
        {
            if (index > 0u)
                name += '_';
            name += segments[index];
        }

        utils::MakeStringLowerCase(name);
        return name;
    }

    std::string NameOfRun(const std::vector<const XAssetInfoGeneric*>& entries, std::unordered_set<std::string>& used)
    {
        const auto first = SplitKey(entries.front()->m_name);
        if (auto name = JoinSegments(first, 1u); used.emplace(name).second)
            return name;

        auto common = first.size();
        for (const auto* entry : entries)
        {
            const auto segments = SplitKey(entry->m_name);
            auto shared = 0uz;
            while (shared < common && shared < segments.size() && segments[shared] == first[shared])
                shared++;
            common = shared;
        }

        auto name = JoinSegments(first, common);
        if (used.emplace(name).second)
            return name;

        for (auto suffix = 2u;; suffix++)
        {
            auto numbered = std::format("{}_{}", name, suffix);
            if (used.emplace(numbered).second)
                return numbered;
        }
    }
} // namespace

namespace IW5
{
    std::vector<LocalizeFile> GetLocalizeFiles(const Zone& zone)
    {
        std::vector<std::vector<const XAssetInfoGeneric*>> runs;
        std::unordered_set<const XAssetInfoGeneric*> listed;
        std::string runPrefix;
        auto inRun = false;
        const auto add = [&runs, &runPrefix, &inRun](const XAssetInfoGeneric* entry)
        {
            auto prefix = SplitKey(entry->m_name).front();
            if (!inRun || prefix != runPrefix)
            {
                runs.emplace_back();
                runPrefix = std::move(prefix);
                inRun = true;
            }
            runs.back().emplace_back(entry);
        };

        for (const auto* asset : zone.m_asset_list)
        {
            if (asset->m_type != ASSET_TYPE_LOCALIZE_ENTRY)
                inRun = false;
            else if (listed.emplace(asset).second)
                add(asset);
        }

        inRun = false;
        for (const auto* asset : zone.m_pools)
        {
            if (asset->m_type == ASSET_TYPE_LOCALIZE_ENTRY && listed.emplace(asset).second)
                add(asset);
        }

        std::vector<LocalizeFile> files;
        std::unordered_set<std::string> used;
        for (auto& run : runs)
        {
            auto name = NameOfRun(run, used);
            files.emplace_back(LocalizeFile{.m_name = std::move(name), .m_entries = std::move(run)});
        }

        return files;
    }

    std::unordered_map<const XAssetInfoGeneric*, std::string> GetLocalizeFileNames(const Zone& zone)
    {
        std::unordered_map<const XAssetInfoGeneric*, std::string> names;
        for (const auto& file : GetLocalizeFiles(zone))
        {
            for (const auto* entry : file.m_entries)
                names.emplace(entry, file.m_name);
        }

        return names;
    }
} // namespace IW5
