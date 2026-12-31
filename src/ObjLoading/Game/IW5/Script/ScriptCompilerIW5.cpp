#include "ScriptCompilerIW5.h"

#include "xsk/gsc/engine/iw5_pc.hpp"
#include "xsk/stdinc.hpp"

#include <exception>
#include <utility>

namespace script
{
    class CompilerIW5::Context
    {
    public:
        Context()
            : m_context(xsk::gsc::instance::server, xsk::gsc::system::pc64),
              m_source_name("script.gsc")
        {
            m_context.init(xsk::gsc::build::prod,
                           [](const xsk::gsc::context*, const std::string&)
                           {
                               return std::pair<xsk::gsc::buffer, std::vector<std::uint8_t>>{};
                           });
        }

        xsk::gsc::iw5_pc::context m_context;
        std::string m_source_name;
    };

    CompilerIW5::CompilerIW5()
        : m_context(std::make_unique<Context>())
    {
    }

    CompilerIW5::~CompilerIW5() = default;

    std::unique_ptr<xsk::gsc::assembly> CompilerIW5::Compile(const std::string& source, const bool markStatements, std::string& error) const
    {
        std::vector<std::uint8_t> data(source.begin(), source.end());

        try
        {
            xsk::gsc::parser parser(&m_context->m_context);
            const auto program = parser.parse_source(m_context->m_source_name, data);

            xsk::gsc::compiler compiler(&m_context->m_context);
            compiler.mark_statements(markStatements);

            return compiler.compile(*program);
        }
        catch (const std::exception& e)
        {
            error = e.what();
            return nullptr;
        }
    }

    void CompilerIW5::Assemble(const xsk::gsc::assembly& assembly, std::vector<std::uint8_t>& bytecode, std::vector<std::uint8_t>& stack) const
    {
        const auto [script, strings, devmap] = m_context->m_context.assembler().assemble(assembly);
        bytecode.assign(script.data, script.data + script.size);
        stack.assign(strings.data, strings.data + strings.size);
    }

    std::unique_ptr<xsk::gsc::assembly> CompilerIW5::Disassemble(const std::vector<std::uint8_t>& bytecode, const std::vector<std::uint8_t>& stack) const
    {
        return m_context->m_context.disassembler().disassemble(bytecode, stack);
    }

    std::string CompilerIW5::Decompile(const xsk::gsc::assembly& assembly) const
    {
        const auto program = m_context->m_context.decompiler().decompile(assembly);
        const auto text = m_context->m_context.printer().print(*program);

        return {text.begin(), text.end()};
    }
} // namespace script
