#include "TechsetDigest.h"

#include "Algorithms/AlgorithmSha256.h"

#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        class Digest
        {
        public:
            Digest()
                : m_hash(cryptography::CreateSha256())
            {
                m_hash->Init();
            }

            void Add(const void* data, const size_t size)
            {
                m_hash->Process(data, size);
            }

            void Add(const std::uint32_t value)
            {
                Add(&value, sizeof(value));
            }

            void Add(const char* text)
            {
                const std::string_view view(text ? text : "");
                Add(static_cast<std::uint32_t>(view.size()));
                Add(view.data(), view.size());
            }

            [[nodiscard]] std::string Value()
            {
                std::vector<unsigned char> bytes(m_hash->GetHashSize());
                m_hash->Finish(bytes.data());

                std::string result;
                for (const auto byte : bytes)
                    result += std::format("{:02x}", byte);
                return result;
            }

        private:
            std::unique_ptr<cryptography::IHashFunction> m_hash;
        };

        const char* WithoutReferencePrefix(const char* name)
        {
            return name && name[0] == ',' ? name + 1 : name;
        }

        template<typename Asset_t>
        std::expected<const Asset_t*, std::string> Resolve(const Asset_t* asset, const asset_type_t type, const char* what, const AssetLookup* lookup)
        {
            if (!asset)
                return std::unexpected(std::format("one of its passes has no {}", what));

            if (!lookup || !asset->name || asset->name[0] != ',')
                return asset;

            const auto* resolved = (*lookup)(type, asset->name + 1);
            if (!resolved)
                return std::unexpected(std::format(R"(its {} "{}" is in none of the zones it was looked up in)", what, asset->name + 1));

            return static_cast<const Asset_t*>(resolved->m_ptr);
        }

        template<typename Shader_t> std::optional<std::string> AddShader(Digest& digest, const Shader_t& shader, const char* what)
        {
            const auto& loadDef = shader.prog.loadDef;
            if (!loadDef.program)
                return std::format(R"(its {} "{}" has no program)", what, WithoutReferencePrefix(shader.name));

            digest.Add(WithoutReferencePrefix(shader.name));
            digest.Add(loadDef.programSize);
            digest.Add(loadDef.loadForRenderer);
            digest.Add(loadDef.program, loadDef.programSize * sizeof(*loadDef.program));
            return std::nullopt;
        }

        template<typename Decl_t> void AddRouting(Digest& digest, const Decl_t& decl)
        {
            digest.Add(decl.streamCount);
            digest.Add(decl.hasOptionalSource ? 1u : 0u);
            for (auto i = 0u; i < decl.streamCount; i++)
            {
                digest.Add(decl.routing.data[i].source);
                digest.Add(decl.routing.data[i].dest);
            }
        }

        template<typename Pass_t> void AddArguments(Digest& digest, const Pass_t& pass)
        {
            const auto argCount = static_cast<unsigned>(static_cast<unsigned char>(pass.perPrimArgCount)) + static_cast<unsigned char>(pass.perObjArgCount)
                                  + static_cast<unsigned char>(pass.stableArgCount);
            digest.Add(static_cast<unsigned char>(pass.perPrimArgCount));
            digest.Add(static_cast<unsigned char>(pass.perObjArgCount));
            digest.Add(static_cast<unsigned char>(pass.stableArgCount));
            digest.Add(static_cast<unsigned char>(pass.customSamplerFlags));

            for (auto i = 0u; i < argCount; i++)
            {
                const auto& arg = pass.args[i];
                digest.Add(arg.type);
                digest.Add(arg.dest);
                switch (arg.type)
                {
                case 1:
                case 7:
                    digest.Add(*arg.u.literalConst, sizeof(*arg.u.literalConst));
                    break;
                case 3:
                case 5:
                    digest.Add(arg.u.codeConst.index);
                    digest.Add(arg.u.codeConst.firstRow);
                    digest.Add(arg.u.codeConst.rowCount);
                    break;
                default:
                    digest.Add(arg.u.nameHash);
                    break;
                }
            }
        }
    } // namespace

    std::expected<std::string, std::string> TechsetDigest(const IW3::MaterialTechniqueSet& techset)
    {
        Digest digest;
        digest.Add(static_cast<std::uint32_t>(techset.worldVertFormat));
        for (const auto* technique : techset.techniques)
        {
            if (!technique)
            {
                digest.Add(0xffffffffu);
                continue;
            }

            digest.Add(technique->name);
            digest.Add(technique->flags);
            digest.Add(technique->passCount);
            for (auto p = 0u; p < technique->passCount; p++)
            {
                const auto& pass = technique->passArray[p];
                if (!pass.vertexDecl || !pass.vertexShader || !pass.pixelShader)
                    return std::unexpected(std::format(R"(a pass of its technique "{}" lacks a vertex declaration or a shader)", technique->name));

                AddRouting(digest, *pass.vertexDecl);
                if (auto error = AddShader(digest, *pass.vertexShader, "vertex shader"))
                    return std::unexpected(std::move(*error));
                if (auto error = AddShader(digest, *pass.pixelShader, "pixel shader"))
                    return std::unexpected(std::move(*error));
                AddArguments(digest, pass);
            }
        }

        return digest.Value();
    }

    namespace
    {
        std::optional<std::string> AddTechnique(Digest& digest, const IW4::MaterialTechnique& technique, const AssetLookup& lookup)
        {
            digest.Add(technique.name);
            digest.Add(technique.flags);
            digest.Add(technique.passCount);
            for (auto p = 0u; p < technique.passCount; p++)
            {
                const auto& pass = technique.passArray[p];
                const auto decl = Resolve(pass.vertexDecl, IW4::ASSET_TYPE_VERTEXDECL, "vertex declaration", &lookup);
                if (!decl)
                    return decl.error();
                const auto vertexShader = Resolve(pass.vertexShader, IW4::ASSET_TYPE_VERTEXSHADER, "vertex shader", &lookup);
                if (!vertexShader)
                    return vertexShader.error();
                const auto pixelShader = Resolve(pass.pixelShader, IW4::ASSET_TYPE_PIXELSHADER, "pixel shader", &lookup);
                if (!pixelShader)
                    return pixelShader.error();

                digest.Add(WithoutReferencePrefix((*decl)->name));
                AddRouting(digest, **decl);
                if (auto error = AddShader(digest, **vertexShader, "vertex shader"))
                    return error;
                if (auto error = AddShader(digest, **pixelShader, "pixel shader"))
                    return error;
                AddArguments(digest, pass);
            }

            return std::nullopt;
        }
    } // namespace

    std::expected<std::string, std::string> TechsetDigest(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
    {
        Digest digest;
        digest.Add(static_cast<std::uint32_t>(techset.worldVertFormat));
        for (const auto* technique : techset.techniques)
        {
            if (!technique)
            {
                digest.Add(0xffffffffu);
                continue;
            }

            if (auto error = AddTechnique(digest, *technique, lookup))
                return std::unexpected(std::move(*error));
        }

        return digest.Value();
    }

    std::expected<std::string, std::string> TechniqueDigest(const IW4::MaterialTechnique& technique, const AssetLookup& lookup)
    {
        Digest digest;
        if (auto error = AddTechnique(digest, technique, lookup))
            return std::unexpected(std::move(*error));
        return digest.Value();
    }
} // namespace porting::iw3_iw4
