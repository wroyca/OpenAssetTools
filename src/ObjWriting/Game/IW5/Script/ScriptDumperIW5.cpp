#include "ScriptDumperIW5.h"

#include "Game/IW5/Script/ScriptCompilerIW5.h"
#include "Game/IW5/Script/ScriptDrawsIW5.h"
#include "ScriptFitterIW5.h"
#include "ScriptSourceIW5.h"
#include "Zone/Definition/ZoneDefinitionStream.h"
#include "xsk/gsc/common/assembly.hpp"
#include "xsk/stdinc.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <zlib.h>

using namespace IW5;

namespace
{
    constexpr std::size_t STREAM_LENGTH = 2000000uz;
    constexpr std::size_t MAX_GAP = 400uz;

    struct WantedDraw
    {
        script::Draw m_draw;
        bool m_checked;
        std::uint64_t m_value;
    };

    struct Insertion
    {
        int m_line;
        int m_column;
        int m_end_line;
        int m_end_column;
        unsigned m_count;
        bool m_braces;
    };

    std::vector<WantedDraw> WantedDraws(const std::vector<script::Draw>& draws, const std::vector<std::uint8_t>& bytecode)
    {
        std::vector<WantedDraw> wanted;
        wanted.reserve(draws.size());

        for (const auto& draw : draws)
        {
            const auto at = draw.m_operand;
            switch (draw.m_kind)
            {
            case script::DrawKind::STRING:
                wanted.emplace_back(draw, true, bytecode[at] | bytecode[at + 1uz] << 8u);
                break;

            case script::DrawKind::FAR_FUNCTION:
                wanted.emplace_back(draw, true, bytecode[at] << 16u | bytecode[at + 1uz] << 8u | bytecode[at + 2uz]);
                break;

            case script::DrawKind::ANIM_TREE:
                wanted.emplace_back(draw, true, bytecode[at]);
                break;

            case script::DrawKind::ANIMATION:
            {
                std::uint64_t value;
                std::memcpy(&value, &bytecode[at], sizeof(value));
                wanted.emplace_back(draw, true, value);
                break;
            }

            case script::DrawKind::SWITCH_CASE:
            {
                std::uint32_t value;
                std::memcpy(&value, &bytecode[at], sizeof(value));
                wanted.emplace_back(draw, true, value);
                break;
            }

            case script::DrawKind::LOCAL_FUNCTION:
            case script::DrawKind::DEVELOPER:
                wanted.emplace_back(draw, false, 0u);
                break;
            }
        }

        return wanted;
    }

    bool Matches(const std::vector<std::uint32_t>& stream, const WantedDraw& wanted, const std::size_t position)
    {
        switch (wanted.m_draw.m_kind)
        {
        case script::DrawKind::FAR_FUNCTION:
            return (((stream[position] << 8u) + stream[position + 1uz]) & 0xFFFFFFu) == wanted.m_value;

        case script::DrawKind::ANIM_TREE:
            return (stream[position] & 0xFFu) == wanted.m_value;

        case script::DrawKind::ANIMATION:
            return (static_cast<std::uint64_t>(stream[position]) << 48u) + (static_cast<std::uint64_t>(stream[position + 1uz]) << 30u)
                       + (static_cast<std::uint64_t>(stream[position + 2uz]) << 12u) + stream[position + 3uz]
                   == wanted.m_value;

        default:
            return stream[position] == wanted.m_value;
        }
    }

    bool Walk(
        const std::vector<std::uint32_t>& stream, const std::vector<WantedDraw>& wanted, std::size_t position, std::vector<unsigned>& gaps, std::size_t& total)
    {
        gaps.assign(wanted.size(), 0u);
        total = 0uz;

        for (auto i = 0uz; i < wanted.size(); i++)
        {
            const auto count = wanted[i].m_draw.m_count;
            if (!wanted[i].m_checked)
            {
                position += count;
                continue;
            }

            auto gap = 0uz;
            while (gap < MAX_GAP && position + gap + 4uz < stream.size() && !Matches(stream, wanted[i], position + gap))
                gap++;

            if (gap >= MAX_GAP || position + gap + 4uz >= stream.size())
                return false;

            gaps[i] = static_cast<unsigned>(gap);
            total += gap;
            position += gap + count;
        }

        return true;
    }

    std::optional<std::pair<std::uint64_t, std::vector<unsigned>>> FindStart(const std::vector<std::uint32_t>& stream, const std::vector<WantedDraw>& wanted)
    {
        auto leading = 0uz;
        const WantedDraw* first = nullptr;
        for (const auto& draw : wanted)
        {
            if (draw.m_checked)
            {
                first = &draw;
                break;
            }

            leading += draw.m_draw.m_count;
        }

        if (!first)
            return std::pair{0u, std::vector<unsigned>(wanted.size(), 0u)};

        std::optional<std::pair<std::uint64_t, std::vector<unsigned>>> best;
        auto bestTotal = std::numeric_limits<std::size_t>::max();
        std::vector<unsigned> gaps;
        for (auto i = leading; i + 4uz < stream.size(); i++)
        {
            if (!Matches(stream, *first, i))
                continue;

            std::size_t total;
            if (!Walk(stream, wanted, i - leading, gaps, total) || total >= bestTotal)
                continue;

            bestTotal = total;
            best.emplace(i - leading, gaps);
            if (total == 0uz)
                break;
        }

        return best;
    }

    std::string PrintlnBlock(const unsigned count)
    {
        std::string block = "/# println(";
        for (auto i = 0u; i < count; i++)
            block += i == 0u ? " \"\"" : ", \"\"";

        return block + " ); #/";
    }

    bool OpensLoneBody(const std::vector<std::string>& lines, const int line)
    {
        auto previous = line - 2;
        while (previous >= 0 && script::IndentOf(lines[previous]) < 0)
            previous--;

        if (previous < 0)
            return false;

        const auto text = lines[previous].substr(script::IndentOf(lines[previous]));
        return text != "{" && (text.starts_with("if") || text.starts_with("else") || text.starts_with("while") || text.starts_with("for"));
    }

    std::optional<std::string> PlaceGaps(const std::string& source,
                                         const std::vector<script::StatementMark>& marks,
                                         const std::vector<WantedDraw>& wanted,
                                         const std::vector<unsigned>& gaps,
                                         script::DrawPlacement& placement)
    {
        auto lines = script::SplitLines(source);
        std::map<std::pair<int, int>, Insertion> insertions;

        for (auto i = 0uz; i < wanted.size(); i++)
        {
            if (gaps[i] == 0u)
                continue;

            const auto index = wanted[i].m_draw.m_instruction;
            std::optional<std::size_t> previous;
            for (auto j = i; j-- > 0uz;)
            {
                if (wanted[j].m_checked)
                {
                    previous = wanted[j].m_draw.m_instruction;
                    break;
                }
            }

            const script::StatementMark* best = nullptr;
            for (const auto& mark : marks)
            {
                if ((!previous || mark.m_instruction > *previous) && mark.m_instruction <= index && script::StartsLine(lines, mark, true))
                    best = &mark;
            }

            if (best)
            {
                const auto prefix = script::StripDeveloperBlocks(lines[best->m_line - 1].substr(0uz, best->m_column - 1));
                const auto braces = prefix.find_first_not_of(' ') != std::string::npos || OpensLoneBody(lines, best->m_line);

                const auto key = std::pair{best->m_line, best->m_column};
                if (const auto existing = insertions.find(key); existing != insertions.end())
                {
                    existing->second.m_count += gaps[i];
                    existing->second.m_braces = existing->second.m_braces || braces;
                }
                else
                    insertions.emplace(key, Insertion{best->m_line, best->m_column, best->m_end_line, best->m_end_column, gaps[i], braces});

                continue;
            }

            const script::StatementMark* loop = nullptr;
            if (previous)
            {
                for (const auto& mark : marks)
                {
                    if (mark.m_instruction <= *previous)
                        loop = &mark;
                }
            }

            if (loop && lines[loop->m_line - 1].compare(loop->m_column - 1, 5uz, "for (") == 0)
            {
                auto& line = lines[loop->m_line - 1];
                const auto begin = static_cast<std::size_t>(loop->m_column - 1) + 5uz;
                auto end = begin;
                auto depth = 0;
                for (; end < line.size(); end++)
                {
                    if (line[end] == '(' || line[end] == '[')
                        depth++;
                    else if (line[end] == ')' || line[end] == ']')
                        depth--;
                    else if (line[end] == ';' && depth == 0)
                        break;
                }

                const auto init = line.substr(begin, end - begin);
                const auto initBegin = init.find_first_not_of(' ');
                if (initBegin != std::string::npos)
                {
                    const std::string indent(loop->m_column - 1, ' ');
                    line = std::format("{}{};\n{}{}\n{}for ( {}",
                                       line.substr(0uz, loop->m_column - 1),
                                       init.substr(initBegin),
                                       indent,
                                       PrintlnBlock(gaps[i]),
                                       indent,
                                       line.substr(end));
                    continue;
                }
            }

            placement.m_skips.emplace_back(index, gaps[i]);
        }

        std::vector<Insertion> ordered;
        ordered.reserve(insertions.size());
        for (const auto& [key, insertion] : insertions)
            ordered.emplace_back(insertion);

        std::ranges::sort(ordered,
                          [](const Insertion& x, const Insertion& y)
                          {
                              return std::tie(x.m_line, x.m_column) > std::tie(y.m_line, y.m_column);
                          });

        for (const auto& insertion : ordered)
        {
            auto block = PrintlnBlock(insertion.m_count) + " ";
            if (insertion.m_braces)
            {
                auto& end = lines[insertion.m_end_line - 1];
                end.insert(std::min<std::size_t>(insertion.m_end_column - 1, end.size()), " }");
                block = "{ " + block;
            }

            lines[insertion.m_line - 1].insert(insertion.m_column - 1, block);
        }

        return script::JoinLines(lines);
    }
} // namespace

namespace script
{
    DumperIW5::DumperIW5() = default;

    DumperIW5::~DumperIW5() = default;

    void DumperIW5::Dump(AssetDumpingContext& context)
    {
        m_placements.clear();

        AbstractAssetDumper::Dump(context);

        const auto file = context.OpenAssetFile(std::format("zone_source/{}_scripts.zone", context.m_zone.m_name));
        if (!file)
            return;

        const ZoneDefinitionOutputStream stream(*file);
        for (const auto& [name, placement] : m_placements)
            stream.WriteMetaData("scriptdraws", std::format("{} {}", name, placement));
    }

    void DumperIW5::DumpAsset(AssetDumpingContext& context, const XAssetInfo<AssetScript::Type>& asset)
    {
        if (!DumpSource(context, asset))
            DumpBinary(context, asset);
    }

    bool DumperIW5::DumpSource(AssetDumpingContext& context, const XAssetInfo<AssetScript::Type>& asset)
    {
        if (context.m_zone.m_pools.GetAssetOrAssetReference(ASSET_TYPE_RAWFILE, std::format("{}.gsc", asset.m_name)))
            return false;

        const auto* scriptFile = asset.Asset();
        if (scriptFile->len < 0 || scriptFile->compressedLen < 0 || scriptFile->bytecodeLen < 0)
            return false;

        std::vector<std::uint8_t> stack(scriptFile->len);
        auto stackSize = static_cast<uLongf>(stack.size());
        if (uncompress(stack.data(), &stackSize, reinterpret_cast<const Bytef*>(scriptFile->buffer), static_cast<uLong>(scriptFile->compressedLen)) != Z_OK
            || stackSize != stack.size())
            return false;

        std::vector<std::uint8_t> bytecode;
        if (scriptFile->bytecode)
            bytecode.assign(scriptFile->bytecode, scriptFile->bytecode + scriptFile->bytecodeLen);

        if (!m_compiler)
            m_compiler = std::make_unique<CompilerIW5>();

        std::string fitted;
        std::string error;
        std::unique_ptr<xsk::gsc::assembly> marked;
        try
        {
            const auto original = m_compiler->Disassemble(bytecode, stack);
            const auto decompiled = m_compiler->Decompile(*original);

            auto fit = FitSourceIW5(*m_compiler, *original, decompiled);
            if (!fit)
            {
                con::warn("Could not fit the source of script \"{}\"; dumping its bytecode", asset.m_name);
                return false;
            }

            fitted = std::move(*fit);
            marked = m_compiler->Compile(fitted, true, error);
        }
        catch (const std::exception& e)
        {
            con::warn("Could not decompile script \"{}\": {}; dumping its bytecode", asset.m_name, e.what());
            return false;
        }

        if (!marked)
            return false;

        const auto wanted = WantedDraws(DrawsOfAssembly(*marked), bytecode);
        if (m_stream.empty())
        {
            m_stream.resize(STREAM_LENGTH + 4uz);
            DrawStream stream(0u);
            for (auto& value : m_stream)
                value = stream.Next();
        }

        const auto start = FindStart(m_stream, wanted);
        if (!start)
        {
            con::warn("Could not place the operands of script \"{}\"; dumping its bytecode", asset.m_name);
            return false;
        }

        DrawPlacement placement;
        placement.m_start = start->first;
        const auto source = PlaceGaps(fitted, MarksOfAssembly(*marked), wanted, start->second, placement);
        if (!source)
            return false;

        const auto compiled = m_compiler->Compile(*source, false, error);
        if (!compiled)
        {
            con::warn("Could not compile the source of script \"{}\": {}; dumping its bytecode", asset.m_name, error);
            return false;
        }

        std::vector<std::uint8_t> newBytecode;
        std::vector<std::uint8_t> newStack;
        m_compiler->Assemble(*compiled, newBytecode, newStack);
        FillOperands(newBytecode, DrawsOfAssembly(*compiled), placement);

        auto compressedSize = compressBound(static_cast<uLong>(newStack.size()));
        std::vector<Bytef> compressed(compressedSize);
        const auto compressedOk =
            compress2(compressed.data(), &compressedSize, newStack.data(), static_cast<uLong>(newStack.size()), Z_BEST_COMPRESSION) == Z_OK;

        if (newBytecode != bytecode || newStack != stack || !compressedOk || compressedSize != static_cast<uLong>(scriptFile->compressedLen)
            || std::memcmp(compressed.data(), scriptFile->buffer, compressedSize) != 0)
        {
            con::warn("The source of script \"{}\" does not compile to its bytecode; dumping its bytecode", asset.m_name);
            return false;
        }

        const auto file = context.OpenAssetFile(std::format("{}.gsc", asset.m_name));
        if (!file)
            return true;

        file->write(source->data(), static_cast<std::streamsize>(source->size()));

        if (placement.m_start != 0u || !placement.m_skips.empty())
            m_placements.emplace(asset.m_name, PlacementToString(placement));

        return true;
    }

    // See https://github.com/xensik/gsc-tool#file-format for an in-depth explanation about the .gscbin format
    void DumperIW5::DumpBinary(AssetDumpingContext& context, const XAssetInfo<AssetScript::Type>& asset)
    {
        auto* scriptFile = asset.Asset();
        const auto assetFile = context.OpenAssetFile(asset.m_name + ".gscbin");

        if (!assetFile)
            return;

        auto& stream = *assetFile;

        // Dump the name and the numeric fields
        stream.write(asset.m_name.c_str(), asset.m_name.size() + 1);
        stream.write(reinterpret_cast<const char*>(&scriptFile->compressedLen), sizeof(scriptFile->compressedLen));
        stream.write(reinterpret_cast<const char*>(&scriptFile->len), sizeof(scriptFile->len));
        stream.write(reinterpret_cast<const char*>(&scriptFile->bytecodeLen), sizeof(scriptFile->bytecodeLen));

        // Dump the buffers
        stream.write(scriptFile->buffer, scriptFile->compressedLen);
        stream.write(reinterpret_cast<char*>(scriptFile->bytecode), scriptFile->bytecodeLen);
    }
} // namespace script
