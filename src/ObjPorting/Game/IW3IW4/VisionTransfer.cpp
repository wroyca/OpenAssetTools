#include "VisionTransfer.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <set>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::array IW3_VISION_KEYS{
            std::string_view("r_glow"),
            std::string_view("r_glowbloomcutoff"),
            std::string_view("r_glowbloomdesaturation"),
            std::string_view("r_glowbloomintensity0"),
            std::string_view("r_glowbloomintensity1"),
            std::string_view("r_glowradius0"),
            std::string_view("r_glowradius1"),
            std::string_view("r_glowskybleedintensity0"),
            std::string_view("r_glowskybleedintensity1"),
            std::string_view("r_filmenable"),
            std::string_view("r_filmbrightness"),
            std::string_view("r_filmcontrast"),
            std::string_view("r_filmdesaturation"),
            std::string_view("r_filminvert"),
            std::string_view("r_filmlighttint"),
            std::string_view("r_filmdarktint"),
        };

        std::string Lower(std::string_view text)
        {
            std::string lowered;
            for (const auto c : text)
                lowered.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
            return lowered;
        }

        bool IsSpace(const char c)
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }

        std::string EncodeBloomCutoff(const std::string_view quoted)
        {
            auto number = quoted.substr(1u, quoted.size() - 2u);
            while (!number.empty() && IsSpace(number.front()))
                number.remove_prefix(1u);
            auto cutoff = 0.0f;
            const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), cutoff);
            if (error != std::errc() || end == number.data())
                return std::string(quoted);
            const auto encoded = cutoff <= 0.03928f / 12.92f ? cutoff * 12.92f : 1.055f * std::pow(cutoff, 1.0f / 2.4f) - 0.055f;
            return std::format("\"{}\"", encoded);
        }

        class VisionReader
        {
        public:
            explicit VisionReader(const std::string_view text)
                : m_text(text)
            {
            }

            bool SkipToToken()
            {
                while (m_position < m_text.size())
                {
                    const auto c = m_text[m_position];
                    if (IsSpace(c))
                        Advance();
                    else if (m_text.substr(m_position).starts_with("//"))
                    {
                        while (m_position < m_text.size() && m_text[m_position] != '\n')
                            Advance();
                    }
                    else if (m_text.substr(m_position).starts_with("/*"))
                    {
                        const auto end = m_text.find("*/", m_position + 2u);
                        const auto stop = end == std::string_view::npos ? m_text.size() : end + 2u;
                        while (m_position < stop)
                            Advance();
                    }
                    else
                        return true;
                }
                return false;
            }

            std::string_view Word()
            {
                const auto begin = m_position;
                while (m_position < m_text.size() && !IsSpace(m_text[m_position]))
                    Advance();
                return m_text.substr(begin, m_position - begin);
            }

            std::string_view RestOfLine()
            {
                while (m_position < m_text.size() && m_text[m_position] != '\n' && IsSpace(m_text[m_position]))
                    Advance();
                const auto begin = m_position;
                while (m_position < m_text.size() && m_text[m_position] != '\n')
                    Advance();
                auto rest = m_text.substr(begin, m_position - begin);
                while (!rest.empty() && IsSpace(rest.back()))
                    rest.remove_suffix(1u);
                return rest;
            }

            [[nodiscard]] unsigned Line() const
            {
                return m_line;
            }

        private:
            void Advance()
            {
                if (m_text[m_position] == '\n')
                    m_line++;
                m_position++;
            }

            std::string_view m_text;
            std::size_t m_position = 0u;
            unsigned m_line = 1u;
        };
    } // namespace

    std::expected<std::string, std::string> TranslateIw3Vision(const std::string_view text)
    {
        std::set<std::string> seen;
        std::string translated;
        VisionReader reader(text);
        while (reader.SkipToToken())
        {
            const auto line = reader.Line();
            const auto name = reader.Word();
            const auto key = Lower(name);
            const auto value = reader.RestOfLine();
            if (std::ranges::find(IW3_VISION_KEYS, key) == IW3_VISION_KEYS.end())
                return std::unexpected(std::format("line {} sets \"{}\", which is not one of the 16 settings IW3's vision loader reads", line, name));
            if (value.size() < 2u || value.front() != '"' || value.back() != '"' || value.substr(1u, value.size() - 2u).find('"') != std::string_view::npos)
                return std::unexpected(std::format("line {} gives \"{}\" a value that is not one quoted string", line, name));
            if (!seen.emplace(key).second)
                continue;
            translated += std::format("{} {}\n", name, key == "r_glowbloomcutoff" ? EncodeBloomCutoff(value) : std::string(value));
        }
        return translated;
    }
} // namespace porting::iw3_iw4
