#pragma once

#include "ScriptReferences.h"

#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW3_GLOBAL_EFFECTS_SCRIPT = "maps/mp/_global_fx.gsc";
    constexpr std::string_view IW4_GLOBAL_EFFECTS_SCRIPT = "maps/mp/_global_fx.gsc";
    constexpr std::string_view IW4X_GLOBAL_EFFECTS_SERVICE = "iw4x\\compatibility\\iw3\\global_fx";
    constexpr std::string_view IW4X_GLOBAL_EFFECTS_FUNCTION = "effects";
    constexpr std::string_view SCRIPT_STRUCT_CLASSNAME = "script_struct";

    struct GlobalEffect
    {
        std::string m_targetname;
        std::string m_id;
        std::string m_effect;
        std::optional<std::string> m_delay;
        std::optional<std::string> m_sound;
        unsigned m_line;

        bool operator==(const GlobalEffect&) const = default;
    };

    struct GlobalEffectTable
    {
        std::optional<std::pair<std::string, std::string>> m_start_delay;
        std::vector<GlobalEffect> m_effects;

        bool operator==(const GlobalEffectTable&) const = default;
    };

    struct GlobalEffectReference
    {
        ScriptAssetKind m_kind;
        std::string m_name;
        std::string m_targetname;
        unsigned m_line;
    };

    [[nodiscard]] std::expected<void, std::string> CheckIw3GlobalEffectsRuntime(std::string_view text);
    [[nodiscard]] std::expected<GlobalEffectTable, std::string> EvaluateGlobalEffects(std::string_view text);
    [[nodiscard]] GlobalEffectTable SelectGlobalEffects(const GlobalEffectTable& table, const std::vector<std::string>& targetnames);
    [[nodiscard]] std::vector<GlobalEffectReference> GlobalEffectReferences(const GlobalEffectTable& table);

    using GlobalEffectRename = std::function<std::string(ScriptAssetKind kind, const std::string& name)>;

    [[nodiscard]] std::string WriteGlobalEffects(const GlobalEffectTable& table, const std::vector<std::string>& claims, const GlobalEffectRename& rename);
    [[nodiscard]] std::string GlobalEffectsInitStatement(std::string_view effectsScriptPath);
} // namespace porting::iw3_iw4
