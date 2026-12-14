#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace porting::iw3_iw4
{
    [[nodiscard]] std::expected<std::string, std::string> TranslateIw3Vision(std::string_view text);
} // namespace porting::iw3_iw4
