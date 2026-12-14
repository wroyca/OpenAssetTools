#include "PixelShaderOutput.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::uint32_t PS_3_0 = 0xffff0300u;
        constexpr std::uint32_t OPCODE_COMMENT = 0xfffe;
        constexpr std::uint32_t OPCODE_END = 0xffff;
        constexpr std::uint32_t RELATIVE_ADDRESSING = 1u << 13;
        constexpr std::uint32_t PREDICATED = 1u << 28;

        constexpr std::uint32_t REG_TEMP = 0;
        constexpr std::uint32_t REG_INPUT = 1;
        constexpr std::uint32_t REG_CONST = 2;
        constexpr std::uint32_t REG_TEXTURE = 3;
        constexpr std::uint32_t REG_CONSTINT = 7;
        constexpr std::uint32_t REG_COLOROUT = 8;
        constexpr std::uint32_t REG_DEPTHOUT = 9;
        constexpr std::uint32_t REG_SAMPLER = 10;
        constexpr std::uint32_t REG_CONSTBOOL = 14;
        constexpr std::uint32_t REG_MISCTYPE = 17;

        enum class Kind : std::uint8_t
        {
            DECLARATION,
            COMPONENT,
            SCALAR,
            HORIZONTAL,
            SAMPLE,
            KILL,
            IF,
            ELSE,
            ENDIF,
            NO_OUTPUT
        };

        struct Instruction
        {
            std::uint32_t m_opcode;
            Kind m_kind;
        };

        constexpr std::array INSTRUCTIONS{
            Instruction{.m_opcode = 0,  .m_kind = Kind::NO_OUTPUT  },
            Instruction{.m_opcode = 1,  .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 2,  .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 3,  .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 4,  .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 5,  .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 6,  .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 7,  .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 8,  .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 9,  .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 10, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 11, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 12, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 13, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 14, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 15, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 18, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 19, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 20, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 21, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 22, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 23, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 24, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 31, .m_kind = Kind::DECLARATION},
            Instruction{.m_opcode = 32, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 33, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 35, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 36, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 37, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 40, .m_kind = Kind::IF         },
            Instruction{.m_opcode = 41, .m_kind = Kind::IF         },
            Instruction{.m_opcode = 42, .m_kind = Kind::ELSE       },
            Instruction{.m_opcode = 43, .m_kind = Kind::ENDIF      },
            Instruction{.m_opcode = 47, .m_kind = Kind::DECLARATION},
            Instruction{.m_opcode = 48, .m_kind = Kind::DECLARATION},
            Instruction{.m_opcode = 65, .m_kind = Kind::KILL       },
            Instruction{.m_opcode = 66, .m_kind = Kind::SAMPLE     },
            Instruction{.m_opcode = 78, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 79, .m_kind = Kind::SCALAR     },
            Instruction{.m_opcode = 80, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 81, .m_kind = Kind::DECLARATION},
            Instruction{.m_opcode = 88, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 90, .m_kind = Kind::HORIZONTAL },
            Instruction{.m_opcode = 91, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 92, .m_kind = Kind::COMPONENT  },
            Instruction{.m_opcode = 93, .m_kind = Kind::SAMPLE     },
            Instruction{.m_opcode = 95, .m_kind = Kind::SAMPLE     },
        };

        using Taint = std::array<bool, 4>;
        using Taints = std::map<std::uint32_t, Taint>;

        struct Branch
        {
            Taints m_before;
            std::optional<Taints> m_then;
        };

        Taints Intersect(const Taints& first, const Taints& second)
        {
            Taints result;
            for (const auto& [key, taint] : first)
            {
                const auto other = second.find(key);
                if (other == second.end())
                    continue;
                Taint both{};
                for (auto component = 0u; component < 4u; component++)
                    both[component] = taint[component] && other->second[component];
                result.emplace(key, both);
            }
            return result;
        }

        std::uint32_t RegisterType(const std::uint32_t token)
        {
            return ((token >> 28) & 7u) | ((token >> 8) & 0x18u);
        }

        std::uint32_t RegisterKey(const std::uint32_t token)
        {
            return RegisterType(token) << 16 | (token & 0x7ffu);
        }

        unsigned SwizzleComponent(const std::uint32_t token, const unsigned component)
        {
            return (token >> (16 + 2 * component)) & 3u;
        }

        std::optional<unsigned> HorizontalComponents(const std::uint32_t opcode, const unsigned sourceIndex)
        {
            switch (opcode)
            {
            case 8:
            case 33:
            case 36:
                return 3u;
            case 9:
                return 4u;
            case 90:
                return sourceIndex < 2u ? 2u : 1u;
            default:
                return std::nullopt;
            }
        }

        bool IsReadableSource(const std::uint32_t type)
        {
            switch (type)
            {
            case REG_TEMP:
            case REG_INPUT:
            case REG_CONST:
            case REG_TEXTURE:
            case REG_CONSTINT:
            case REG_CONSTBOOL:
            case REG_MISCTYPE:
            case REG_SAMPLER:
                return true;
            default:
                return false;
            }
        }

        bool IsWritableDestination(const std::uint32_t type)
        {
            return type == REG_TEMP || type == REG_COLOROUT || type == REG_DEPTHOUT;
        }
    } // namespace

    std::expected<unsigned, std::string> SamplerTextureType(const std::span<const std::uint32_t> program, const unsigned sampler)
    {
        if (program.empty() || (program[0] & 0xffff0000u) != 0xffff0000u)
            return std::unexpected("it is not a pixel shader program");

        auto position = 1u;
        while (position < program.size())
        {
            const auto start = position;
            const auto token = program[position];
            const auto opcode = token & 0xffffu;
            if (opcode == OPCODE_END)
                break;
            if (opcode == OPCODE_COMMENT)
            {
                position += 1u + ((token >> 16) & 0x7fffu);
                continue;
            }

            const auto length = (token >> 24) & 0xfu;
            if (position + 1u + length > program.size())
                return std::unexpected(std::format("its instruction at token {} runs past the end of the program", start));
            if (opcode == 31 && length == 2u)
            {
                const auto usage = program[position + 1u];
                const auto destination = program[position + 2u];
                if (RegisterType(destination) == REG_SAMPLER && (destination & 0x7ffu) == sampler)
                    return (usage >> 27) & 0xfu;
            }
            position += 1u + length;
        }

        return std::unexpected(std::format("it doesn't declare sampler {}", sampler));
    }

    std::expected<SamplerChannelOutput, std::string>
        TraceSamplerChannel(const std::span<const std::uint32_t> program, const unsigned sampler, const unsigned channel)
    {
        if (program.empty() || program[0] != PS_3_0)
            return std::unexpected("it is not a ps_3_0 program");
        if (channel > 3u)
            return std::unexpected(std::format("channel {} doesn't exist", channel));

        Taints taints;
        std::vector<Branch> branches;
        auto kill = false;
        auto taintOf = [&taints](const std::uint32_t key) -> Taint
        {
            const auto taint = taints.find(key);
            return taint == taints.end() ? Taint{} : taint->second;
        };

        auto position = 1u;
        while (position < program.size())
        {
            const auto start = position;
            const auto token = program[position];
            const auto opcode = token & 0xffffu;
            if (opcode == OPCODE_END)
            {
                if (!branches.empty())
                    return std::unexpected("it ends inside a branch");
                const auto output = taintOf(REG_COLOROUT << 16);
                return SamplerChannelOutput{.m_alpha = output[3], .m_color = output[0] || output[1] || output[2], .m_kill = kill};
            }

            if (opcode == OPCODE_COMMENT)
            {
                position += 1u + ((token >> 16) & 0x7fffu);
                continue;
            }

            const auto instruction = std::ranges::find(INSTRUCTIONS, opcode, &Instruction::m_opcode);
            if (instruction == INSTRUCTIONS.end())
                return std::unexpected(std::format("its instruction at token {} has opcode {}, which the analysis doesn't model", start, opcode));
            if (token & PREDICATED)
                return std::unexpected(std::format("its instruction at token {} is predicated", start));

            const auto length = (token >> 24) & 0xfu;
            if (position + 1u + length > program.size())
                return std::unexpected(std::format("its instruction at token {} runs past the end of the program", start));

            const auto parameters = program.subspan(position + 1u, length);
            position += 1u + length;

            if (instruction->m_kind == Kind::DECLARATION)
                continue;

            if (std::ranges::any_of(parameters,
                                    [](const std::uint32_t parameter)
                                    {
                                        return (parameter & RELATIVE_ADDRESSING) != 0;
                                    }))
                return std::unexpected(std::format("its instruction at token {} uses relative addressing", start));

            if (instruction->m_kind == Kind::NO_OUTPUT)
                continue;

            if (instruction->m_kind == Kind::IF)
            {
                for (const auto source : parameters)
                {
                    if (!IsReadableSource(RegisterType(source)))
                        return std::unexpected(std::format("its branch at token {} reads a register of type {}", start, RegisterType(source)));
                }
                branches.emplace_back(Branch{.m_before = taints, .m_then = std::nullopt});
                continue;
            }

            if (instruction->m_kind == Kind::ELSE)
            {
                if (branches.empty() || branches.back().m_then)
                    return std::unexpected(std::format("its else at token {} has no open branch", start));
                branches.back().m_then = std::move(taints);
                taints = branches.back().m_before;
                continue;
            }

            if (instruction->m_kind == Kind::ENDIF)
            {
                if (branches.empty())
                    return std::unexpected(std::format("its endif at token {} has no open branch", start));
                auto& branch = branches.back();
                taints = Intersect(branch.m_then ? *branch.m_then : branch.m_before, taints);
                branches.pop_back();
                continue;
            }

            if (instruction->m_kind == Kind::KILL)
            {
                if (parameters.size() != 1)
                    return std::unexpected(std::format("its texkill at token {} doesn't take one register", start));
                const auto type = RegisterType(parameters[0]);
                if (type != REG_TEMP && type != REG_TEXTURE)
                    return std::unexpected(std::format("its texkill at token {} reads a register of type {}", start, type));
                const auto mask = (parameters[0] >> 16) & 0xfu;
                const auto taint = taintOf(RegisterKey(parameters[0]));
                for (auto component = 0u; component < 4u; component++)
                {
                    if ((mask & (1u << component)) && taint[component] && branches.empty())
                        kill = true;
                }
                continue;
            }

            if (parameters.empty())
                return std::unexpected(std::format("its instruction at token {} has no destination", start));

            const auto destination = parameters[0];
            if (!IsWritableDestination(RegisterType(destination)))
                return std::unexpected(std::format("its instruction at token {} writes a register of type {}", start, RegisterType(destination)));

            const auto mask = (destination >> 16) & 0xfu;
            const auto sources = parameters.subspan(1);
            for (const auto source : sources)
            {
                if (!IsReadableSource(RegisterType(source)))
                    return std::unexpected(std::format("its instruction at token {} reads a register of type {}", start, RegisterType(source)));
            }

            Taint result{};
            if (instruction->m_kind == Kind::SAMPLE)
            {
                if (sources.size() < 2)
                    return std::unexpected(std::format("its texture sample at token {} has no sampler", start));
                const auto samplerToken = sources[1];
                if (RegisterType(samplerToken) != REG_SAMPLER)
                    return std::unexpected(std::format("its texture sample at token {} doesn't name a sampler", start));
                if ((samplerToken & 0x7ffu) == sampler)
                {
                    for (auto component = 0u; component < 4u; component++)
                        result[component] = SwizzleComponent(samplerToken, component) == channel;
                }
            }
            else
            {
                for (auto component = 0u; component < 4u; component++)
                {
                    for (auto index = 0u; index < sources.size(); index++)
                    {
                        const auto source = sources[index];
                        const auto taint = taintOf(RegisterKey(source));
                        if (instruction->m_kind == Kind::HORIZONTAL)
                        {
                            const auto read = HorizontalComponents(opcode, index);
                            if (!read)
                                result[component] = result[component] || std::ranges::any_of(taint, std::identity());
                            else
                            {
                                for (auto c = 0u; c < *read; c++)
                                    result[component] = result[component] || taint[SwizzleComponent(source, c)];
                            }
                        }
                        else if (instruction->m_kind == Kind::SCALAR)
                            result[component] = result[component] || taint[SwizzleComponent(source, 0)];
                        else
                            result[component] = result[component] || taint[SwizzleComponent(source, component)];
                    }
                }
            }

            auto& target = taints[RegisterKey(destination)];
            for (auto component = 0u; component < 4u; component++)
            {
                if (mask & (1u << component))
                    target[component] = result[component];
            }
        }

        return std::unexpected("it has no end token");
    }
} // namespace porting::iw3_iw4
