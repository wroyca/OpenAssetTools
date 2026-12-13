#include "CommonLocalizeLoader.h"

#include "Localize/LocalizeCommon.h"
#include "Localize/Parsing/LocalizeFileReader.h"
#include "Utils/StringUtils.h"

#include <format>
#include <vector>

CommonLocalizeLoader::CommonLocalizeLoader(ISearchPath& searchPath, Zone& zone)
    : m_search_path(searchPath),
      m_zone(zone)
{
}

std::string CommonLocalizeLoader::GetFileName(const std::string& assetName) const
{
    return std::format("{}/localizedstrings/{}.str", LocalizeCommon::GetNameOfLanguage(m_zone.m_language), assetName);
}

AssetCreationResult CommonLocalizeLoader::CreateLocalizeAsset(const std::string& assetName, AssetCreationContext& context)
{
    std::string fileName = GetFileName(assetName);

    const auto file = m_search_path.Open(fileName);
    if (!file.IsOpen())
        return AssetCreationResult::NoAction();

    LocalizeFileReader reader(*file.m_stream, assetName, m_zone.m_language, *this);

    std::vector<CommonLocalizeEntry> localizeEntries;
    if (!reader.ReadLocalizeFile(localizeEntries))
        return AssetCreationResult::Failure();

    auto lastResult = AssetCreationResult::Failure();
    for (const auto& entry : localizeEntries)
    {
        lastResult = CreateAssetFromCommonAsset(entry, context);
        if (!lastResult.HasBeenSuccessful())
            return lastResult;
    }

    return lastResult;
}

AssetCreationResult CommonLocalizeLoader::CreateLocalizeEntryAsset(const std::string& key, AssetCreationContext& context)
{
    const auto prefixEnd = key.find('_');
    if (prefixEnd == std::string::npos)
        return AssetCreationResult::NoAction();

    auto prefix = key.substr(0, prefixEnd);
    utils::MakeStringLowerCase(prefix);
    if (!m_prefix_files.emplace(prefix).second)
        return AssetCreationResult::NoAction();

    const auto file = m_search_path.Open(GetFileName(prefix));
    if (!file.IsOpen())
        return AssetCreationResult::NoAction();

    LocalizeFileReader reader(*file.m_stream, prefix, m_zone.m_language, *this);

    std::vector<CommonLocalizeEntry> localizeEntries;
    if (!reader.ReadLocalizeFile(localizeEntries))
        return AssetCreationResult::Failure();

    auto result = AssetCreationResult::NoAction();
    for (const auto& entry : localizeEntries)
    {
        auto entryResult = CreateAssetFromCommonAsset(entry, context);
        if (!entryResult.HasBeenSuccessful())
            return entryResult;

        if (entry.m_key == key)
            result = entryResult;
    }

    return result;
}

bool CommonLocalizeLoader::CheckLocalizeEntryForDuplicates(const std::string& key)
{
    const auto existingEntry = m_keys.find(key);
    if (existingEntry != m_keys.end())
        return false;

    m_keys.emplace(key);
    return true;
}
