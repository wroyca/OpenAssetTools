#pragma once

#include "Parsing/Menu/Domain/CommonMenuDef.h"

#include <string>

namespace menu
{
    std::string CreateLayoutDescription(const CommonMenuDef& menu);

    std::string GetLayoutDescriptionName(const std::string& menuName);
} // namespace menu
