#include "RawFileDumperIW3.h"

#include <string>

using namespace IW3;

namespace raw_file
{
    void DumperIW3::DumpAsset(AssetDumpingContext& context, const XAssetInfo<RawFile>& asset)
    {
        const auto* rawFile = asset.Asset();

        if (rawFile->len == 0)
        {
            const auto folder = asset.m_name + "/";
            for (const auto* other : context.m_zone.m_pools)
            {
                if ((other->m_type == ASSET_TYPE_RAWFILE || other->m_type == ASSET_TYPE_MENULIST || other->m_type == ASSET_TYPE_STRINGTABLE)
                    && other->m_name.starts_with(folder))
                    return;
            }
        }

        const auto assetFile = context.OpenAssetFile(asset.m_name);

        if (!assetFile)
            return;

        auto& stream = *assetFile;
        stream.write(rawFile->buffer, rawFile->len);
    }
} // namespace raw_file
