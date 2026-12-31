#include "ScriptDrawsIW5.h"

#include "xsk/gsc/common/assembly.hpp"
#include "xsk/gsc/common/types.hpp"
#include "xsk/stdinc.hpp"

#include <charconv>
#include <format>
#include <sstream>
#include <unordered_set>

using xsk::gsc::opcode;

namespace
{
    constexpr std::uint32_t MULTIPLIER = 214013u;
    constexpr std::uint32_t INCREMENT = 2531011u;
    constexpr std::uint32_t SEED = 1u;

    bool IsFarFunction(const opcode code)
    {
        switch (code)
        {
        case opcode::OP_ScriptFarFunctionCall:
        case opcode::OP_ScriptFarFunctionCall2:
        case opcode::OP_ScriptFarMethodCall:
        case opcode::OP_ScriptFarThreadCall:
        case opcode::OP_ScriptFarMethodThreadCall:
        case opcode::OP_ScriptFarChildThreadCall:
        case opcode::OP_ScriptFarMethodChildThreadCall:
        case opcode::OP_GetFarFunction:
            return true;
        default:
            return false;
        }
    }

    bool IsLocalFunction(const opcode code)
    {
        switch (code)
        {
        case opcode::OP_ScriptLocalFunctionCall:
        case opcode::OP_ScriptLocalFunctionCall2:
        case opcode::OP_ScriptLocalMethodCall:
        case opcode::OP_ScriptLocalThreadCall:
        case opcode::OP_ScriptLocalMethodThreadCall:
        case opcode::OP_ScriptLocalChildThreadCall:
        case opcode::OP_ScriptLocalMethodChildThreadCall:
        case opcode::OP_GetLocalFunction:
            return true;
        default:
            return false;
        }
    }

    void AddSwitchCases(std::vector<script::Draw>& draws, const xsk::gsc::instruction& instruction)
    {
        const auto stringType = std::to_string(static_cast<int>(xsk::gsc::switch_type::string));

        auto entry = 0uz;
        for (auto i = 1uz; i < instruction.data.size(); entry++)
        {
            if (instruction.data[i] == "default")
            {
                i += 2uz;
                continue;
            }

            if (instruction.data[i + 1uz] == stringType)
                draws.emplace_back(script::DrawKind::SWITCH_CASE, instruction.index, instruction.index + 3uz + entry * 7uz, 1u);

            i += 4uz;
        }
    }

    void WriteLittleEndian(std::vector<std::uint8_t>& bytecode, const std::size_t offset, const std::uint64_t value, const std::size_t size)
    {
        for (auto i = 0uz; i < size; i++)
            bytecode[offset + i] = static_cast<std::uint8_t>(value >> (8u * i));
    }
} // namespace

namespace script
{
    DrawStream::DrawStream(std::uint64_t position)
        : m_state(SEED)
    {
        auto multiplier = MULTIPLIER;
        auto increment = INCREMENT;
        while (position != 0u)
        {
            if ((position & 1u) != 0u)
                m_state = m_state * multiplier + increment;

            increment = increment * multiplier + increment;
            multiplier = multiplier * multiplier;
            position >>= 1u;
        }
    }

    std::uint32_t DrawStream::Next()
    {
        m_state = m_state * MULTIPLIER + INCREMENT;
        return (m_state >> 16u) & 0x7FFFu;
    }

    std::vector<Draw> DrawsOfAssembly(const xsk::gsc::assembly& assembly)
    {
        std::vector<Draw> draws;

        for (const auto& function : assembly.functions)
        {
            for (const auto& instruction : function->instructions)
            {
                const auto index = instruction->index;

                if (instruction->opcode == opcode::OP_DevBlock)
                    draws.emplace_back(DrawKind::DEVELOPER, index, 0uz, static_cast<unsigned>(std::stoul(instruction->data[0])));
                else if (instruction->opcode == opcode::OP_GetString || instruction->opcode == opcode::OP_GetIString)
                    draws.emplace_back(DrawKind::STRING, index, index + 1uz, 1u);
                else if (IsFarFunction(instruction->opcode))
                    draws.emplace_back(DrawKind::FAR_FUNCTION, index, index + 1uz, 2u);
                else if (IsLocalFunction(instruction->opcode))
                    draws.emplace_back(DrawKind::LOCAL_FUNCTION, index, 0uz, 2u);
                else if (instruction->opcode == opcode::OP_GetAnimTree)
                    draws.emplace_back(DrawKind::ANIM_TREE, index, index + 1uz, 1u);
                else if (instruction->opcode == opcode::OP_GetAnimation)
                    draws.emplace_back(DrawKind::ANIMATION, index, index + 1uz, 4u);
                else if (instruction->opcode == opcode::OP_endswitch)
                    AddSwitchCases(draws, *instruction);
            }
        }

        return draws;
    }

    void FillOperands(std::vector<std::uint8_t>& bytecode, const std::vector<Draw>& draws, const DrawPlacement& placement)
    {
        DrawStream stream(placement.m_start);
        std::unordered_set<std::size_t> skipped;

        for (const auto& draw : draws)
        {
            if (draw.m_kind != DrawKind::DEVELOPER && !skipped.contains(draw.m_instruction))
            {
                for (const auto& skip : placement.m_skips)
                {
                    if (skip.m_instruction != draw.m_instruction)
                        continue;

                    for (auto i = 0u; i < skip.m_count; i++)
                        stream.Next();

                    skipped.emplace(draw.m_instruction);
                }
            }

            switch (draw.m_kind)
            {
            case DrawKind::STRING:
                WriteLittleEndian(bytecode, draw.m_operand, stream.Next(), 2uz);
                break;

            case DrawKind::FAR_FUNCTION:
            {
                const auto first = stream.Next();
                const auto second = stream.Next();
                const auto value = ((first << 8u) + second) & 0xFFFFFFu;
                bytecode[draw.m_operand] = static_cast<std::uint8_t>(value >> 16u);
                bytecode[draw.m_operand + 1uz] = static_cast<std::uint8_t>(value >> 8u);
                bytecode[draw.m_operand + 2uz] = static_cast<std::uint8_t>(value);
                break;
            }

            case DrawKind::ANIM_TREE:
                bytecode[draw.m_operand] = static_cast<std::uint8_t>(stream.Next());
                break;

            case DrawKind::ANIMATION:
            {
                std::uint64_t parts[4];
                for (auto& part : parts)
                    part = stream.Next();

                WriteLittleEndian(bytecode, draw.m_operand, (parts[0] << 48u) + (parts[1] << 30u) + (parts[2] << 12u) + parts[3], 8uz);
                break;
            }

            case DrawKind::SWITCH_CASE:
                WriteLittleEndian(bytecode, draw.m_operand, stream.Next(), 4uz);
                break;

            case DrawKind::LOCAL_FUNCTION:
            case DrawKind::DEVELOPER:
                for (auto i = 0u; i < draw.m_count; i++)
                    stream.Next();
                break;
            }
        }
    }

    std::string PlacementToString(const DrawPlacement& placement)
    {
        auto value = std::format("{}", placement.m_start);
        for (const auto& skip : placement.m_skips)
            value += std::format(" {}:{}", skip.m_instruction, skip.m_count);

        return value;
    }

    std::optional<DrawPlacement> PlacementFromString(const std::string& value)
    {
        std::istringstream stream(value);
        std::string field;

        DrawPlacement placement;
        if (!(stream >> field))
            return std::nullopt;

        if (const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(), placement.m_start);
            error != std::errc() || end != field.data() + field.size())
            return std::nullopt;

        while (stream >> field)
        {
            const auto separator = field.find(':');
            if (separator == std::string::npos)
                return std::nullopt;

            DrawSkip skip{};
            const auto* begin = field.data();
            const auto* middle = begin + separator;
            const auto* end = begin + field.size();
            if (std::from_chars(begin, middle, skip.m_instruction).ec != std::errc() || std::from_chars(middle + 1, end, skip.m_count).ec != std::errc())
                return std::nullopt;

            placement.m_skips.emplace_back(skip);
        }

        return placement;
    }
} // namespace script
