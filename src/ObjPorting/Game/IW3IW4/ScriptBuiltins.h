#pragma once

#include <string_view>

namespace porting::iw3_iw4
{
    [[nodiscard]] bool IsIw3Function(std::string_view name);
    [[nodiscard]] bool IsIw3Method(std::string_view name);
    [[nodiscard]] bool IsIw4Function(std::string_view name);
    [[nodiscard]] bool IsIw4Method(std::string_view name);
} // namespace porting::iw3_iw4
