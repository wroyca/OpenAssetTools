#pragma once

#include "Game/IW4/IW4.h"

#include <optional>
#include <string>

namespace porting::iw3_iw4
{
    [[nodiscard]] std::optional<std::string> Iw4RawFileText(const IW4::RawFile& raw);
} // namespace porting::iw3_iw4
