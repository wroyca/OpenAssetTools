#pragma once

#include "ScriptReferences.h"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace porting::iw3_iw4
{
    enum class BuiltinCorrespondence : std::uint8_t
    {
        SAME,
        ADAPTED,
        IW3_ONLY,
        UNESTABLISHED,
        UNKNOWN,
    };

    struct BuiltinRule
    {
        BuiltinCorrespondence m_correspondence;
        bool m_developer;
        std::string_view m_evidence;
    };

    [[nodiscard]] BuiltinRule Iw3BuiltinRule(std::string_view name, bool method);
    [[nodiscard]] std::string_view BuiltinCorrespondenceName(BuiltinCorrespondence correspondence);

    [[nodiscard]] std::expected<std::vector<ScriptEdit>, std::string> AdaptBuiltinCall(const ScriptAnalysis& analysis, const ScriptCall& call);

    enum class SharedFunctionUse : std::uint8_t
    {
        CALL,
        CREATEFX_CLIENT_FORMAT,
    };

    struct SharedFunctionRule
    {
        std::string_view m_path;
        std::string_view m_function;
        SharedFunctionUse m_use;
        std::string_view m_evidence;
    };

    [[nodiscard]] const SharedFunctionRule* Iw3SharedFunctionRule(std::string_view path, std::string_view function);
    [[nodiscard]] const std::vector<SharedFunctionRule>& Iw3SharedFunctionRules();

    [[nodiscard]] bool IsDevelopmentEntryPoint(std::string_view path, std::string_view function);

    struct ScriptFunctionName
    {
        std::string_view m_path;
        std::string_view m_function;
    };

    struct LifecycleService
    {
        std::string_view m_name;
        std::vector<std::pair<ScriptFunctionName, ScriptFunctionName>> m_functions;
        std::vector<std::string_view> m_targetnames;
        std::vector<std::string_view> m_keys;
    };

    [[nodiscard]] const std::vector<LifecycleService>& Iw3LifecycleServices();

    [[nodiscard]] std::expected<std::string, std::string> Iw4xCharacterSet(std::string_view team, std::string_view faction, std::string_view soldierType);
} // namespace porting::iw3_iw4
