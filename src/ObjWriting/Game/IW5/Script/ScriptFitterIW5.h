#pragma once

#include "Game/IW5/Script/ScriptCompilerIW5.h"

#include <optional>
#include <string>

namespace script
{
    [[nodiscard]] std::optional<std::string> FitSourceIW5(const CompilerIW5& compiler, const xsk::gsc::assembly& original, const std::string& source);
} // namespace script
