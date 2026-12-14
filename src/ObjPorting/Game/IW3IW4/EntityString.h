#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    constexpr std::size_t MAX_SPAWN_VARS = 64u;
    constexpr std::size_t MAX_SPAWN_VAR_CHARS = 2048u;
    constexpr std::size_t MAX_TOKEN_CHARS = 1023u;

    struct EntityProperty
    {
        std::string m_key;
        std::string m_value;

        friend bool operator==(const EntityProperty&, const EntityProperty&) = default;
    };

    struct MapEntity
    {
        [[nodiscard]] const std::string* First(std::string_view key) const;
        [[nodiscard]] const std::string* Last(std::string_view key) const;
        [[nodiscard]] std::size_t Count(std::string_view key) const;
        [[nodiscard]] std::string Classname() const;

        std::vector<EntityProperty> m_properties;

        friend bool operator==(const MapEntity&, const MapEntity&) = default;
    };

    [[nodiscard]] bool SameKey(std::string_view a, std::string_view b);

    [[nodiscard]] std::expected<std::vector<MapEntity>, std::string> ParseEntityString(std::string_view text);
    [[nodiscard]] std::optional<std::string> CheckEntity(const MapEntity& entity);
    [[nodiscard]] std::expected<std::string, std::string> SerializeEntities(const std::vector<MapEntity>& entities);
} // namespace porting::iw3_iw4
