#pragma once

#include "ScriptReferences.h"

#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::string_view IW3_DESTRUCTIBLE_RUNTIME = "maps/mp/_destructible.gsc";
    constexpr std::string_view IW3_DESTRUCTIBLE_TYPES = "maps/mp/_destructible_types.gsc";
    constexpr std::string_view IW3_DESTRUCTIBLE_TARGETNAME = "destructible";
    constexpr std::string_view IW3_DELETE_ON_LOAD_TARGETNAME = "delete_on_load";
    constexpr std::string_view IW4X_DESTRUCTIBLE_SERVICE = "iw4x\\compatibility\\iw3\\destructible";
    constexpr std::string_view IW4X_DESTRUCTIBLE_TYPES_FUNCTION = "types";

    enum class DestructibleOperation : std::uint8_t
    {
        CREATE,
        PART,
        STATE,
        FX,
        LOOPFX,
        HEALTHDRAIN,
        SOUND,
        LOOPSOUND,
        ANIM,
        PHYSICS,
        EXPLODE,
    };

    enum class DestructibleValueKind : std::uint8_t
    {
        UNDEFINED,
        STRING,
        NUMBER,
        ANIMATION,
        ANIMTREE,
    };

    struct DestructibleValue
    {
        DestructibleValueKind m_kind;
        std::string m_text;

        bool operator==(const DestructibleValue&) const = default;
    };

    struct DestructibleStep
    {
        DestructibleOperation m_operation;
        std::vector<DestructibleValue> m_arguments;
        unsigned m_line;

        bool operator==(const DestructibleStep&) const = default;
    };

    struct DestructibleType
    {
        std::string m_name;
        bool m_created = false;
        std::vector<DestructibleStep> m_steps;

        bool operator==(const DestructibleType&) const = default;
    };

    struct DestructibleReference
    {
        ScriptAssetKind m_kind;
        std::string m_name;
        std::string m_type;
        unsigned m_line;
    };

    [[nodiscard]] std::string_view DestructibleOperationName(DestructibleOperation operation);
    [[nodiscard]] std::uint64_t ScriptFingerprint(const std::vector<ScriptToken>& tokens);
    [[nodiscard]] std::expected<void, std::string> CheckIw3DestructibleRuntime(std::string_view text);
    [[nodiscard]] std::expected<std::vector<DestructibleType>, std::string> EvaluateIw3DestructibleTypes(std::string_view text,
                                                                                                         const std::vector<std::string>& types);
    [[nodiscard]] std::vector<DestructibleReference> DestructibleReferences(const std::vector<DestructibleType>& types);

    using DestructibleRename = std::function<std::string(ScriptAssetKind kind, const std::string& name)>;

    [[nodiscard]] std::string WriteDestructibleTypes(const std::vector<DestructibleType>& types, const DestructibleRename& rename);
    [[nodiscard]] std::string DestructibleInitStatement(std::string_view typesScriptPath);
} // namespace porting::iw3_iw4
