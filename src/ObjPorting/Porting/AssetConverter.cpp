#include "AssetConverter.h"

#include "Game/IW3ToIW4/AssetConvertersIW3ToIW4.h"
#include "Game/IW4ToIW3/AssetConvertersIW4ToIW3.h"

namespace porting
{
    const IAssetConverter* FindAssetConverter(const GameId sourceGame, const GameId destinationGame, const asset_type_t sourceAssetType)
    {
        if (sourceGame == GameId::IW3 && destinationGame == GameId::IW4)
            return iw3_to_iw4::FindAssetConverter(sourceAssetType);

        if (sourceGame == GameId::IW4 && destinationGame == GameId::IW3)
            return iw4_to_iw3::FindAssetConverter(sourceAssetType);

        return nullptr;
    }

    const IAssetConverter* FindAssetConverter(const GameId sourceGame, const GameId destinationGame, const XAssetInfoGeneric& sourceAsset)
    {
        if (sourceGame == GameId::IW3 && destinationGame == GameId::IW4)
            return iw3_to_iw4::FindAssetConverter(sourceAsset);

        return FindAssetConverter(sourceGame, destinationGame, sourceAsset.m_type);
    }
} // namespace porting
