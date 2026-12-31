#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace xsk::gsc
{
    struct assembly;
}

namespace script
{
    enum class DrawKind : std::uint8_t
    {
        STRING,
        FAR_FUNCTION,
        LOCAL_FUNCTION,
        ANIM_TREE,
        ANIMATION,
        SWITCH_CASE,
        DEVELOPER,
    };

    struct Draw
    {
        DrawKind m_kind;
        std::size_t m_instruction;
        std::size_t m_operand;
        unsigned m_count;
    };

    struct DrawSkip
    {
        std::size_t m_instruction;
        unsigned m_count;
    };

    struct DrawPlacement
    {
        std::uint64_t m_start = 0u;
        std::vector<DrawSkip> m_skips;
    };

    class DrawStream
    {
    public:
        explicit DrawStream(std::uint64_t position);

        std::uint32_t Next();

    private:
        std::uint32_t m_state;
    };

    [[nodiscard]] std::vector<Draw> DrawsOfAssembly(const xsk::gsc::assembly& assembly);
    void FillOperands(std::vector<std::uint8_t>& bytecode, const std::vector<Draw>& draws, const DrawPlacement& placement);

    [[nodiscard]] std::string PlacementToString(const DrawPlacement& placement);
    [[nodiscard]] std::optional<DrawPlacement> PlacementFromString(const std::string& value);
} // namespace script
