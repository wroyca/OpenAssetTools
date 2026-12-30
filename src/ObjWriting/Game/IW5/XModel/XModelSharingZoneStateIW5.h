#pragma once

#include "Dumping/IZoneAssetDumperState.h"
#include "Game/IW5/IW5.h"

#include <unordered_map>

namespace IW5
{
    class XModelSharingZoneState final : public IZoneAssetDumperState
    {
    public:
        void SetZone(const Zone& zone) override;

        [[nodiscard]] const XModel* GetPartsLoader(const XModel* model) const;

    private:
        std::unordered_map<const XModel*, const XModel*> m_parts_loaders;
    };
} // namespace IW5
