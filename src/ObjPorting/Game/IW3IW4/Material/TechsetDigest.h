#pragma once

#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Porting/AssetLookup.h"

#include <cstdint>
#include <expected>
#include <string>

namespace porting::iw3_iw4
{
    [[nodiscard]] std::expected<std::string, std::string> TechsetDigest(const IW3::MaterialTechniqueSet& techset);
    [[nodiscard]] std::expected<std::string, std::string> TechsetDigest(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup);
    [[nodiscard]] std::expected<std::string, std::string> TechniqueDigest(const IW4::MaterialTechnique& technique, const AssetLookup& lookup);
} // namespace porting::iw3_iw4
