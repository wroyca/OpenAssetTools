#pragma once

#include "XAnim/XAnimCommon.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace xanim
{
    enum class QuatRounding : uint8_t
    {
        DOUBLE_SQUARE,
        FLOAT_SQUARE
    };

    std::expected<std::unique_ptr<CommonXAnimParts>, std::string> LoadCompiledXAnim(std::istream& stream, QuatRounding rounding);
}
