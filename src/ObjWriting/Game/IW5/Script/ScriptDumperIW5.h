#pragma once

#include "Dumping/AbstractAssetDumper.h"
#include "Game/IW5/IW5.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace script
{
    class CompilerIW5;

    class DumperIW5 final : public AbstractAssetDumper<IW5::AssetScript>
    {
    public:
        DumperIW5();
        ~DumperIW5() override;
        DumperIW5(const DumperIW5& other) = delete;
        DumperIW5(DumperIW5&& other) noexcept = delete;
        DumperIW5& operator=(const DumperIW5& other) = delete;
        DumperIW5& operator=(DumperIW5&& other) noexcept = delete;

        void Dump(AssetDumpingContext& context) override;

    protected:
        void DumpAsset(AssetDumpingContext& context, const XAssetInfo<IW5::AssetScript::Type>& asset) override;

    private:
        bool DumpSource(AssetDumpingContext& context, const XAssetInfo<IW5::AssetScript::Type>& asset);
        static void DumpBinary(AssetDumpingContext& context, const XAssetInfo<IW5::AssetScript::Type>& asset);

        std::unique_ptr<CompilerIW5> m_compiler;
        std::vector<std::uint32_t> m_stream;
        std::map<std::string, std::string> m_placements;
    };
} // namespace script
