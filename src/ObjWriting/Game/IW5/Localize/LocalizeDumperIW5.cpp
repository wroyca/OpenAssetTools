#include "LocalizeDumperIW5.h"

#include "Dumping/Localize/StringFileDumper.h"
#include "Game/IW5/Localize/LocalizeFilesIW5.h"
#include "Localize/LocalizeCommon.h"
#include "Utils/Logging/Log.h"

#include <format>

using namespace IW5;

namespace localize
{
    void DumperIW5::Dump(AssetDumpingContext& context)
    {
        auto localizeAssets = context.m_zone.m_pools.PoolAssets<AssetLocalize>();
        if (localizeAssets.empty())
            return;

        const auto language = LocalizeCommon::GetNameOfLanguage(context.m_zone.m_language);
        for (const auto& file : GetLocalizeFiles(context.m_zone))
        {
            const auto assetFile = context.OpenAssetFile(std::format("{}/localizedstrings/{}.str", language, file.m_name));
            if (!assetFile)
            {
                con::error("Could not create string file \"{}\" for dumping localized strings of zone '{}'", file.m_name, context.m_zone.m_name);
                continue;
            }

            StringFileDumper stringFileDumper(context.m_zone, *assetFile);

            stringFileDumper.SetLanguageName(language);

            // Magic string. Original string files do have this config file. The purpose of the config file is unknown though.
            stringFileDumper.SetConfigFile(R"(C:/trees/cod3/cod3/bin/StringEd.cfg)");

            stringFileDumper.SetNotes("");

            for (const auto* entry : file.m_entries)
                stringFileDumper.WriteLocalizeEntry(entry->m_name, static_cast<const XAssetInfo<LocalizeEntry>*>(entry)->Asset()->value);

            stringFileDumper.Finalize();
        }

        context.IncrementProgress();
    }
} // namespace localize
