#pragma once

#include "Dumping/IZoneAssetDumperState.h"
#include "Game/IW3/IW3.h"

#include <map>
#include <unordered_map>
#include <utility>

namespace IW3
{
    class XModelSharingZoneState final : public IZoneAssetDumperState
    {
    public:
        void SetZone(const Zone& zone) override;

        [[nodiscard]] const XModel* GetPartsLoader(const XModel* model) const;

        [[nodiscard]] const std::pair<const XModel*, unsigned>* GetSurfsLoader(const XModel* model, unsigned lod) const;

    private:
        std::unordered_map<const XModel*, const XModel*> m_parts_loaders;
        std::map<std::pair<const XModel*, unsigned>, std::pair<const XModel*, unsigned>> m_surfs_loaders;
    };
} // namespace IW3
