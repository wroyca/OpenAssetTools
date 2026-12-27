#pragma once

#include "Asset/AssetRegistration.h"
#include "Porting/ConversionContext.h"
#include "Porting/DependencyIdentity.h"

#include <cstddef>
#include <expected>
#include <string>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    inline constexpr std::size_t MAX_PHYSICS_SOUND_PREFIX = 63u;

    struct PhysicsSound
    {
        const char* m_prefix;
        bool m_per_surface;
    };

    [[nodiscard]] std::string GeneratedPhysicsSoundPrefix(GameId sourceGame, const std::string& sourcePrefix);

    [[nodiscard]] std::vector<std::pair<std::string, std::string>> PlannedPhysicsSoundsIW3ToIW4(const IdentityQuery& query, const std::string& prefix);

    std::expected<PhysicsSound, std::string>
        TransferPhysicsSoundIW3ToIW4(ConversionContext& conversion, const char* prefix, GenericAssetRegistration& registration);
    std::expected<PhysicsSound, std::string>
        TransferPhysicsSoundIW4ToIW3(ConversionContext& conversion, const char* prefix, bool perSurface, GenericAssetRegistration& registration);
} // namespace porting::iw3_iw4
