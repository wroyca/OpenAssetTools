#include "EntityString.h"

#include <algorithm>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        char Lower(const char c)
        {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        }

        class Tokenizer
        {
        public:
            explicit Tokenizer(const std::string_view text)
                : m_text(text.substr(0u, std::min(text.find('\0'), text.size()))),
                  m_position(0u),
                  m_line(1u)
            {
            }

            std::expected<std::optional<std::string>, std::string> Next()
            {
                if (auto error = SkipSpaceAndComments())
                    return std::unexpected(std::move(*error));
                if (m_position >= m_text.size())
                    return std::nullopt;

                const auto c = m_text[m_position];
                if (c == '"')
                    return ReadQuoted();
                if (c == '{' || c == '}')
                {
                    m_position++;
                    return std::string(1u, c);
                }
                return std::unexpected(std::format("line {} has an unquoted token starting with '{}', which the converter doesn't read", m_line, c));
            }

            [[nodiscard]] std::size_t Line() const
            {
                return m_line;
            }

        private:
            std::optional<std::string> SkipSpaceAndComments()
            {
                while (m_position < m_text.size())
                {
                    const auto c = m_text[m_position];
                    if (static_cast<unsigned char>(c) <= ' ')
                    {
                        if (c == '\n')
                            m_line++;
                        m_position++;
                        continue;
                    }
                    if (c == '/' && m_position + 1u < m_text.size() && m_text[m_position + 1u] == '/')
                    {
                        while (m_position < m_text.size() && m_text[m_position] != '\n')
                            m_position++;
                        continue;
                    }
                    if (c == '/' && m_position + 1u < m_text.size() && m_text[m_position + 1u] == '*')
                    {
                        const auto end = m_text.find("*/", m_position + 2u);
                        const auto stop = end == std::string_view::npos ? m_text.size() : end + 2u;
                        m_line += static_cast<std::size_t>(
                            std::count(m_text.begin() + static_cast<std::ptrdiff_t>(m_position), m_text.begin() + static_cast<std::ptrdiff_t>(stop), '\n'));
                        m_position = stop;
                        continue;
                    }
                    break;
                }
                return std::nullopt;
            }

            std::expected<std::optional<std::string>, std::string> ReadQuoted()
            {
                const auto line = m_line;
                std::string token;
                auto length = 0u;
                m_position++;
                while (true)
                {
                    if (m_position >= m_text.size())
                        return std::unexpected(std::format("line {} has a quoted token without its closing quote", line));
                    auto c = m_text[m_position++];
                    if (c == '"')
                        break;
                    if (c == '\\' && m_position < m_text.size() && (m_text[m_position] == '"' || m_text[m_position] == '\\'))
                        c = m_text[m_position++];
                    else if (c == '\n')
                        m_line++;
                    length++;
                    token.push_back(c);
                }
                if (length > MAX_TOKEN_CHARS)
                {
                    return std::unexpected(std::format("line {} has a token of {} characters, which both engines cut to {}", line, length, MAX_TOKEN_CHARS));
                }
                return token;
            }

            std::string_view m_text;
            std::size_t m_position;
            std::size_t m_line;
        };
    } // namespace

    bool SameKey(const std::string_view a, const std::string_view b)
    {
        return a.size() == b.size()
               && std::ranges::equal(a,
                                     b,
                                     [](const char x, const char y)
                                     {
                                         return Lower(x) == Lower(y);
                                     });
    }

    const std::string* MapEntity::First(const std::string_view key) const
    {
        for (const auto& property : m_properties)
        {
            if (SameKey(property.m_key, key))
                return &property.m_value;
        }
        return nullptr;
    }

    const std::string* MapEntity::Last(const std::string_view key) const
    {
        for (auto it = m_properties.rbegin(); it != m_properties.rend(); ++it)
        {
            if (SameKey(it->m_key, key))
                return &it->m_value;
        }
        return nullptr;
    }

    std::size_t MapEntity::Count(const std::string_view key) const
    {
        return static_cast<std::size_t>(std::ranges::count_if(m_properties,
                                                              [key](const EntityProperty& property)
                                                              {
                                                                  return SameKey(property.m_key, key);
                                                              }));
    }

    std::string MapEntity::Classname() const
    {
        const auto* classname = First("classname");
        return classname ? *classname : std::string();
    }

    std::expected<std::vector<MapEntity>, std::string> ParseEntityString(const std::string_view text)
    {
        Tokenizer tokenizer(text);
        std::vector<MapEntity> entities;
        while (true)
        {
            auto open = tokenizer.Next();
            if (!open)
                return std::unexpected(std::move(open.error()));
            if (!*open)
                return entities;
            if (!(*open)->starts_with('{'))
                return std::unexpected(std::format("line {} has \"{}\" where an entity's opening brace is expected", tokenizer.Line(), **open));

            auto& entity = entities.emplace_back();
            while (true)
            {
                auto key = tokenizer.Next();
                if (!key)
                    return std::unexpected(std::move(key.error()));
                if (!*key)
                    return std::unexpected(std::format("entity {} has no closing brace", entities.size() - 1u));
                if ((*key)->starts_with('}'))
                    break;

                auto value = tokenizer.Next();
                if (!value)
                    return std::unexpected(std::move(value.error()));
                if (!*value)
                    return std::unexpected(std::format("entity {} has no closing brace", entities.size() - 1u));
                if ((*value)->starts_with('}'))
                    return std::unexpected(std::format("entity {} has a key \"{}\" without a value", entities.size() - 1u, **key));
                entity.m_properties.emplace_back(std::move(**key), std::move(**value));
            }
            if (auto error = CheckEntity(entity))
                return std::unexpected(std::format("entity {}: {}", entities.size() - 1u, *error));
        }
    }

    std::optional<std::string> CheckEntity(const MapEntity& entity)
    {
        if (entity.m_properties.size() > MAX_SPAWN_VARS)
            return std::format("it has {} key-value pairs, more than the {} both engines read", entity.m_properties.size(), MAX_SPAWN_VARS);

        auto characters = 0u;
        for (const auto& [key, value] : entity.m_properties)
        {
            for (const auto* token : {&key, &value})
            {
                if (token->size() > MAX_TOKEN_CHARS)
                    return std::format("its token \"{}\" has {} characters, which both engines cut to {}", *token, token->size(), MAX_TOKEN_CHARS);
                if (token->find('\0') != std::string::npos)
                    return std::format("its token \"{}\" contains a null character", *token);
                characters += static_cast<unsigned>(token->size()) + 1u;
            }
            if (key.starts_with('}'))
                return std::format("its key \"{}\" starts with a closing brace, which both engines read as the entity's end", key);
            if (value.starts_with('}'))
                return std::format("its value \"{}\" starts with a closing brace, which both engines refuse", value);
        }
        if (characters > MAX_SPAWN_VAR_CHARS)
            return std::format("its keys and values take {} characters, more than the {} both engines hold", characters, MAX_SPAWN_VAR_CHARS);
        return std::nullopt;
    }

    std::expected<std::string, std::string> SerializeEntities(const std::vector<MapEntity>& entities)
    {
        std::string text;
        const auto quote = [&text](const std::string& token)
        {
            text.push_back('"');
            for (const auto c : token)
            {
                if (c == '"' || c == '\\')
                    text.push_back('\\');
                text.push_back(c);
            }
            text.push_back('"');
        };

        for (auto i = 0u; i < entities.size(); i++)
        {
            if (auto error = CheckEntity(entities[i]))
                return std::unexpected(std::format("entity {}: {}", i, *error));
            text += "{\n";
            for (const auto& [key, value] : entities[i].m_properties)
            {
                quote(key);
                text.push_back(' ');
                quote(value);
                text.push_back('\n');
            }
            text += "}\n";
        }
        return text;
    }
} // namespace porting::iw3_iw4
