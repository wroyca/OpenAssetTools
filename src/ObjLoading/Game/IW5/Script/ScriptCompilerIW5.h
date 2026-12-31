#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace xsk::gsc
{
    struct assembly;
}

namespace script
{
    class CompilerIW5
    {
    public:
        CompilerIW5();
        ~CompilerIW5();
        CompilerIW5(const CompilerIW5& other) = delete;
        CompilerIW5(CompilerIW5&& other) noexcept = delete;
        CompilerIW5& operator=(const CompilerIW5& other) = delete;
        CompilerIW5& operator=(CompilerIW5&& other) noexcept = delete;

        [[nodiscard]] std::unique_ptr<xsk::gsc::assembly> Compile(const std::string& source, bool markStatements, std::string& error) const;
        void Assemble(const xsk::gsc::assembly& assembly, std::vector<std::uint8_t>& bytecode, std::vector<std::uint8_t>& stack) const;
        [[nodiscard]] std::unique_ptr<xsk::gsc::assembly> Disassemble(const std::vector<std::uint8_t>& bytecode, const std::vector<std::uint8_t>& stack) const;
        [[nodiscard]] std::string Decompile(const xsk::gsc::assembly& assembly) const;

    private:
        class Context;

        std::unique_ptr<Context> m_context;
    };
} // namespace script
