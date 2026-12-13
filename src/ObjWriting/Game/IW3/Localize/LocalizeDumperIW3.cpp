#include "LocalizeDumperIW3.h"

#include "Dumping/Localize/StringFileDumper.h"
#include "Localize/LocalizeCommon.h"
#include "Utils/Logging/Log.h"
#include "Utils/StringUtils.h"

#include <format>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

using namespace IW3;

namespace
{
    std::string LocalizeFileOfKey(const std::string& key)
    {
        auto fileName = key.substr(0, key.find('_'));
        utils::MakeStringLowerCase(fileName);

        return fileName;
    }
} // namespace

namespace localize
{
    void DumperIW3::Dump(AssetDumpingContext& context)
    {
        auto localizeAssets = context.m_zone.m_pools.PoolAssets<AssetLocalize>();
        if (localizeAssets.empty())
            return;

        std::vector<const XAssetInfo<LocalizeEntry>*> entries;
        std::unordered_set<const XAssetInfoGeneric*> listed;
        for (const auto* asset : context.m_zone.m_asset_list)
        {
            if (asset->m_type == ASSET_TYPE_LOCALIZE_ENTRY && listed.emplace(asset).second)
                entries.emplace_back(static_cast<const XAssetInfo<LocalizeEntry>*>(asset));
        }
        for (const auto* localizeEntry : localizeAssets)
        {
            if (!listed.contains(localizeEntry))
                entries.emplace_back(localizeEntry);
        }

        std::map<std::string, std::vector<const XAssetInfo<LocalizeEntry>*>> files;
        for (const auto* localizeEntry : entries)
            files[LocalizeFileOfKey(localizeEntry->m_name)].emplace_back(localizeEntry);

        const auto language = LocalizeCommon::GetNameOfLanguage(context.m_zone.m_language);
        for (const auto& [fileName, fileEntries] : files)
        {
            const auto assetFile = context.OpenAssetFile(std::format("{}/localizedstrings/{}.str", language, fileName));
            if (!assetFile)
            {
                con::error("Could not create string file \"{}\" for dumping localized strings of zone '{}'", fileName, context.m_zone.m_name);
                continue;
            }

            StringFileDumper stringFileDumper(context.m_zone, *assetFile);

            stringFileDumper.SetLanguageName(language);

            // Magic string. Original string files do have this config file. The purpose of the config file is unknown though.
            stringFileDumper.SetConfigFile(R"(C:/trees/cod3/cod3/bin/StringEd.cfg)");

            stringFileDumper.SetNotes("");

            for (const auto* localizeEntry : fileEntries)
                stringFileDumper.WriteLocalizeEntry(localizeEntry->m_name, localizeEntry->Asset()->value);

            stringFileDumper.Finalize();
        }

        context.IncrementProgress();
    }
} // namespace localize
