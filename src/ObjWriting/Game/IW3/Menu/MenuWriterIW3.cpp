#include "MenuWriterIW3.h"

#include "Game/IW3/MenuConstantsIW3.h"
#include "Menu/AbstractMenuWriter.h"
#include "ObjWriting.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

using namespace IW3;

namespace
{
    // Set this to true to skip interpretative expression dumping
    constexpr auto DUMP_NAIVE = false;

    class HiddenParenthesesFinder
    {
    public:
        explicit HiddenParenthesesFinder(const statement_s& statement)
            : m_statement(statement),
              m_entry_count(static_cast<size_t>(std::max(statement.numEntries, 0)))
        {
        }

        std::optional<std::vector<unsigned>> Find()
        {
            if (m_entry_count == 0u)
                return std::nullopt;

            for (auto i = 0uz; i < m_entry_count; i++)
            {
                if (!m_statement.entries[i])
                    return std::nullopt;
            }

            m_leading_parenthesis = IsOperator(0u, OP_LEFTPAREN);

            auto hidden = m_leading_parenthesis ? 1 : 0;
            for (auto i = 0uz; i < m_entry_count; i++)
            {
                if (IsOperator(i, OP_LEFTPAREN) || IsFunction(i))
                    hidden--;
                else if (IsOperator(i, OP_RIGHTPAREN))
                    hidden++;

                if (IsOperator(i, OP_NOT) || IsFunction(i))
                    m_candidates.emplace_back(i);
            }

            if (hidden <= 0 || hidden > 3 || m_candidates.empty())
                return std::nullopt;

            std::vector<unsigned> counts(m_entry_count, 0u);
            if (Place(counts, static_cast<unsigned>(hidden), 0u))
                return counts;

            return std::nullopt;
        }

    private:
        enum class Token : std::uint8_t
        {
            OPERAND,
            OPEN,
            CLOSE,
            COMMA,
            NEGATION,
            FUNCTION,
            BINARY
        };

        [[nodiscard]] bool IsOperator(const size_t index, const int op) const
        {
            const auto* entry = m_statement.entries[index];
            return entry->type == EET_OPERATOR && entry->data.op == op;
        }

        [[nodiscard]] bool IsFunction(const size_t index) const
        {
            const auto* entry = m_statement.entries[index];
            return entry->type == EET_OPERATOR && entry->data.op >= OP_FIRSTFUNCTIONCALL;
        }

        bool Place(std::vector<unsigned>& counts, const unsigned remaining, const size_t firstCandidate)
        {
            if (remaining == 0u)
                return IsExpression(counts);

            for (auto candidate = firstCandidate; candidate < m_candidates.size(); candidate++)
            {
                counts[m_candidates[candidate]]++;
                if (Place(counts, remaining - 1u, candidate))
                    return true;
                counts[m_candidates[candidate]]--;
            }

            return false;
        }

        bool IsExpression(const std::vector<unsigned>& counts)
        {
            m_tokens.clear();
            for (auto i = 0uz; i < m_entry_count; i++)
            {
                const auto* entry = m_statement.entries[i];
                if (entry->type != EET_OPERATOR)
                    m_tokens.emplace_back(Token::OPERAND);
                else if (entry->data.op == OP_LEFTPAREN)
                    m_tokens.emplace_back(Token::OPEN);
                else if (entry->data.op == OP_RIGHTPAREN)
                    m_tokens.emplace_back(Token::CLOSE);
                else if (entry->data.op == OP_COMMA)
                    m_tokens.emplace_back(Token::COMMA);
                else if (entry->data.op == OP_NOT)
                    m_tokens.emplace_back(Token::NEGATION);
                else if (entry->data.op >= OP_FIRSTFUNCTIONCALL)
                    m_tokens.emplace_back(Token::FUNCTION);
                else
                    m_tokens.emplace_back(Token::BINARY);

                m_tokens.insert(m_tokens.end(), counts[i], Token::OPEN);
            }

            if (m_leading_parenthesis)
                m_tokens.emplace_back(Token::CLOSE);

            if (m_leading_parenthesis)
            {
                auto depth = 0;
                for (auto i = 0uz; i < m_tokens.size(); i++)
                {
                    if (m_tokens[i] == Token::OPEN || m_tokens[i] == Token::FUNCTION)
                        depth++;
                    else if (m_tokens[i] == Token::CLOSE && --depth == 0 && i + 1u < m_tokens.size())
                        return false;
                }
            }

            m_position = 0u;
            return ParseExpression() && m_position == m_tokens.size();
        }

        bool ParseExpression()
        {
            if (!ParseUnary())
                return false;

            while (m_position < m_tokens.size() && m_tokens[m_position] == Token::BINARY)
            {
                m_position++;
                if (!ParseUnary())
                    return false;
            }

            return true;
        }

        bool ParseUnary()
        {
            while (m_position < m_tokens.size() && m_tokens[m_position] == Token::NEGATION)
                m_position++;

            if (m_position >= m_tokens.size())
                return false;

            switch (m_tokens[m_position++])
            {
            case Token::OPERAND:
                return true;

            case Token::OPEN:
                return ParseExpression() && Expect(Token::CLOSE);

            case Token::FUNCTION:
                if (m_position < m_tokens.size() && m_tokens[m_position] == Token::CLOSE)
                    return Expect(Token::CLOSE);

                if (!ParseExpression())
                    return false;

                while (m_position < m_tokens.size() && m_tokens[m_position] == Token::COMMA)
                {
                    m_position++;
                    if (!ParseExpression())
                        return false;
                }

                return Expect(Token::CLOSE);

            default:
                return false;
            }
        }

        bool Expect(const Token token)
        {
            if (m_position >= m_tokens.size() || m_tokens[m_position] != token)
                return false;

            m_position++;
            return true;
        }

        const statement_s& m_statement;
        size_t m_entry_count;
        bool m_leading_parenthesis = false;
        std::vector<size_t> m_candidates;
        std::vector<Token> m_tokens;
        size_t m_position = 0u;
    };

    size_t FindStatementClosingParenthesis(const statement_s& statement, const size_t openingParenthesisPosition)
    {
        assert(statement.numEntries >= 0);
        assert(openingParenthesisPosition < static_cast<size_t>(statement.numEntries));

        const auto statementEnd = static_cast<size_t>(statement.numEntries);

        // The openingParenthesisPosition does not necessarily point to an actual opening parenthesis operator. That's fine though.
        // We will pretend it does since the game does sometimes leave out opening parenthesis from the entries.
        auto currentParenthesisDepth = 1;
        for (auto currentSearchPosition = openingParenthesisPosition + 1; currentSearchPosition < statementEnd; currentSearchPosition++)
        {
            const auto* expEntry = statement.entries[currentSearchPosition];
            if (!expEntry || expEntry->type != EET_OPERATOR)
                continue;

            // Any function means a "left out" left paren
            if (expEntry->data.op == OP_LEFTPAREN || expEntry->data.op >= OP_FIRSTFUNCTIONCALL)
            {
                currentParenthesisDepth++;
            }
            else if (expEntry->data.op == OP_RIGHTPAREN)
            {
                if (currentParenthesisDepth > 0)
                    currentParenthesisDepth--;
                if (currentParenthesisDepth == 0)
                    return currentSearchPosition;
            }
        }

        return statementEnd;
    }

    class MenuWriter final : public menu::AbstractBaseWriter, public menu::IWriterIW3
    {
    public:
        explicit MenuWriter(std::ostream& stream)
            : AbstractBaseWriter(stream)
        {
        }

        void WriteMenu(const menuDef_t& menu) override
        {
            StartMenuDefScope();
            WriteMenuData(menu);
            EndScope();
        }

        void Start() override
        {
            AbstractBaseWriter::Start();
        }

        void End() override
        {
            AbstractBaseWriter::End();
        }

        void IncludeMenu(const std::string& menuPath) const override
        {
            AbstractBaseWriter::IncludeMenu(menuPath);
        }

    private:
        static bool HasStatement(const statement_s& statement)
        {
            return statement.numEntries > 0 && statement.entries;
        }

        void WriteStatementNaive(const statement_s& statement) const
        {
            const auto entryCount = static_cast<size_t>(statement.numEntries);

            const auto missingClosingParenthesis = statement.numEntries > 0 && statement.entries[0]->type == EET_OPERATOR
                                                   && statement.entries[0]->data.op == OP_LEFTPAREN
                                                   && FindStatementClosingParenthesis(statement, 0) >= static_cast<size_t>(statement.numEntries);

            for (auto i = 0uz; i < entryCount; i++)
            {
                const auto& entry = statement.entries[i];
                if (entry->type == EET_OPERAND)
                {
                    size_t pos = i;
                    bool discard = false;
                    WriteStatementOperand(statement, pos, discard);
                }
                else
                {
                    assert(entry->data.op >= 0 && static_cast<unsigned>(entry->data.op) < std::extent_v<decltype(g_expFunctionNames)>);
                    if (entry->data.op >= 0 && static_cast<unsigned>(entry->data.op) < std::extent_v<decltype(g_expFunctionNames)>)
                        m_stream << g_expFunctionNames[entry->data.op];
                    if (entry->data.op >= OP_FIRSTFUNCTIONCALL)
                        m_stream << "(";
                }
            }

            if (missingClosingParenthesis)
                m_stream << ")";
        }

        void WriteStatementOperator(const statement_s& statement, size_t& currentPos, bool& spaceNext) const
        {
            const auto& expEntry = statement.entries[currentPos];

            if (spaceNext && expEntry->data.op != OP_COMMA)
                m_stream << " ";

            if (expEntry->data.op == OP_LEFTPAREN)
            {
                const auto closingParenPos = FindStatementClosingParenthesis(statement, currentPos);
                m_stream << "(";
                WriteStatementEntryRange(statement, currentPos + 1, closingParenPos);
                m_stream << ")";

                currentPos = closingParenPos + 1;
                spaceNext = true;
            }
            else
            {
                if (expEntry->data.op >= 0 && static_cast<unsigned>(expEntry->data.op) < std::extent_v<decltype(g_expFunctionNames)>)
                    m_stream << g_expFunctionNames[expEntry->data.op];

                if (expEntry->data.op >= OP_FIRSTFUNCTIONCALL)
                {
                    // Functions do not have opening parenthesis in the entries. We can just pretend they do though
                    const auto closingParenPos = FindStatementClosingParenthesis(statement, currentPos);
                    m_stream << "(";
                    WriteStatementEntryRange(statement, currentPos + 1, closingParenPos);
                    m_stream << ")";
                    currentPos = closingParenPos + 1;
                }
                else
                    currentPos++;

                spaceNext = expEntry->data.op != OP_NOT;
            }
        }

        void WriteStatementOperand(const statement_s& statement, size_t& currentPos, bool& spaceNext) const
        {
            const auto& expEntry = statement.entries[currentPos];

            if (spaceNext)
                m_stream << " ";

            const auto& operand = expEntry->data.operand;

            switch (operand.dataType)
            {
            case VAL_FLOAT:
                m_stream << operand.internals.floatVal;
                break;

            case VAL_INT:
                m_stream << operand.internals.intVal;
                break;

            case VAL_STRING:
                WriteEscapedString(operand.internals.stringVal);
                break;

            default:
                break;
            }

            currentPos++;
            spaceNext = true;
        }

        void WriteStatementEntryRange(const statement_s& statement, const size_t startOffset, const size_t endOffset) const
        {
            assert(startOffset <= endOffset);
            assert(endOffset <= static_cast<size_t>(statement.numEntries));

            auto currentPos = startOffset;
            auto spaceNext = false;
            while (currentPos < endOffset)
            {
                const auto& expEntry = statement.entries[currentPos];

                if (expEntry->type == EET_OPERATOR)
                {
                    WriteStatementOperator(statement, currentPos, spaceNext);
                }
                else
                {
                    WriteStatementOperand(statement, currentPos, spaceNext);
                }
            }
        }

        void WriteStatement(const statement_s& statement) const
        {
            if (!HasStatement(statement))
                return;

            WriteStatementEntryRange(statement, 0, static_cast<size_t>(statement.numEntries));
        }

        void WriteStatementSkipInitialUnnecessaryParenthesis(const statement_s& statement) const
        {
            if (!HasStatement(statement))
                return;

            const auto statementEnd = static_cast<size_t>(statement.numEntries);

            if (statement.numEntries >= 1 && statement.entries[0]->type == EET_OPERATOR && statement.entries[0]->data.op == OP_LEFTPAREN)
            {
                const auto parenthesisEnd = FindStatementClosingParenthesis(statement, 0);

                if (parenthesisEnd >= statementEnd)
                    WriteStatementEntryRange(statement, 1, statementEnd);
                else if (parenthesisEnd == statementEnd - 1)
                    WriteStatementEntryRange(statement, 1, statementEnd - 1);
                else
                    WriteStatementEntryRange(statement, 0, statementEnd);
            }
            else
            {
                WriteStatementEntryRange(statement, 0, statementEnd);
            }
        }

        void WriteStatementProperty(const std::string& propertyKey, const statement_s& linkedStatement, const bool isBooleanStatement) const
        {
            if (!HasStatement(linkedStatement))
                return;

            expressionEntry leftParenthesis{};
            leftParenthesis.type = EET_OPERATOR;
            leftParenthesis.data.op = OP_LEFTPAREN;

            auto statement = linkedStatement;
            std::vector<expressionEntry*> entries;
            if (const auto hidden = HiddenParenthesesFinder(linkedStatement).Find())
            {
                for (auto i = 0uz; i < hidden->size(); i++)
                {
                    entries.emplace_back(linkedStatement.entries[i]);
                    entries.insert(entries.end(), (*hidden)[i], &leftParenthesis);
                }

                statement.numEntries = static_cast<int>(entries.size());
                statement.entries = entries.data();
            }

            Indent();
            WriteKey(propertyKey);

            if (isBooleanStatement && !DUMP_NAIVE && (statement.entries[0]->type != EET_OPERATOR || statement.entries[0]->data.op != OP_LEFTPAREN))
            {
                m_stream << "when ";
                WriteStatementEntryRange(statement, 0, static_cast<size_t>(statement.numEntries));
                m_stream << ";\n";
            }
            else if (isBooleanStatement)
            {
                m_stream << "when(";
                if constexpr (DUMP_NAIVE)
                    WriteStatementNaive(statement);
                else
                    WriteStatementSkipInitialUnnecessaryParenthesis(statement);
                m_stream << ");\n";
            }
            else
            {
                if constexpr (DUMP_NAIVE)
                    WriteStatementNaive(statement);
                else
                    WriteStatement(statement);
                m_stream << ";\n";
            }
        }

        // #define WRITE_ORIGINAL_SCRIPT
        void WriteUnconditionalScript(const char* script) const
        {
#ifdef WRITE_ORIGINAL_SCRIPT
            Indent();
            m_stream << script << "\n";
            return;
#endif

            const auto tokenList = CreateScriptTokenList(script);

            auto isNewStatement = true;
            for (const auto& token : tokenList)
            {
                if (isNewStatement)
                {
                    Indent();
                    if (token == ";")
                    {
                        m_stream << ";\n";
                        continue;
                    }
                }

                if (token == ";")
                {
                    m_stream << ";\n";
                    isNewStatement = true;
                    continue;
                }

                if (!isNewStatement)
                    m_stream << " ";
                else
                    isNewStatement = false;

                if (DoesTokenNeedQuotationMarks(token))
                    WriteEscapedString(token);
                else
                    m_stream << token;
            }

            if (!isNewStatement)
                m_stream << "\n";
        }

        void WriteScriptProperty(const std::string& propertyKey, const char* script)
        {
            if (!script)
                return;

            Indent();
            m_stream << propertyKey << "\n";
            Indent();
            m_stream << "{\n";
            IncIndent();
            if (script[0])
                WriteUnconditionalScript(script);
            DecIndent();
            Indent();
            m_stream << "}\n";
        }

        void WriteRectProperty(const std::string& propertyKey, const rectDef_s& rect) const
        {
            Indent();
            WriteKey(propertyKey);
            m_stream << rect.x << " " << rect.y << " " << rect.w << " " << rect.h << " " << rect.horzAlign << " " << rect.vertAlign << "\n";
        }

        void WriteMaterialProperty(const std::string& propertyKey, const Material* material) const
        {
            if (!material || !material->info.name)
                return;

            const auto* materialName = material->info.name;
            if (materialName[0] == ',')
                materialName++;
            WriteStringProperty(propertyKey, materialName);
        }

        void WriteSoundAliasProperty(const std::string& propertyKey, const snd_alias_list_t* soundAlias) const
        {
            if (soundAlias)
                WriteStringProperty(propertyKey, soundAlias->aliasName);
        }

        void WriteItemKeyHandlers(const ItemKeyHandler* handler)
        {
            for (const auto* current = handler; current; current = current->next)
            {
                std::string key;
                if (current->key >= '!' && current->key <= '~' && current->key != '"')
                    key = std::format("execKey \"{}\"", static_cast<char>(current->key));
                else
                    key = std::format("execKeyInt {}", current->key);

                WriteScriptProperty(key, current->action);
            }
        }

        void WriteMultiTokenStringProperty(const std::string& propertyKey, const char* value) const
        {
            if (!value)
                return;

            Indent();
            WriteKey(propertyKey);
            m_stream << "{ ";

            const auto tokenList = CreateScriptTokenList(value);
            auto firstToken = true;
            for (const auto& token : tokenList)
            {
                if (firstToken)
                    firstToken = false;
                else
                    m_stream << ";";

                WriteEscapedString(token);
            }
            if (!firstToken)
                m_stream << " ";
            m_stream << "}\n";
        }

        void WriteColumnProperty(const listBoxDef_s& listBox) const
        {
            if (listBox.numColumns <= 0)
                return;

            Indent();
            WriteKey("columns");
            m_stream << listBox.numColumns << "\n";

            const auto columnCount = std::min<size_t>(listBox.numColumns, std::size(listBox.columnInfo));
            for (size_t columnIndex = 0u; columnIndex < columnCount; columnIndex++)
            {
                const auto& column = listBox.columnInfo[columnIndex];

                Indent();
                for (auto i = 0u; i < MENU_KEY_SPACING; i++)
                    m_stream << " ";

                m_stream << column.pos << " " << column.width << " " << column.maxChars << " " << column.alignment << "\n";
            }
        }

        void WriteListBoxProperties(const itemDef_s& item)
        {
            if (item.type != ITEM_TYPE_LISTBOX || !item.typeData.listBox)
                return;

            const auto& listBox = *item.typeData.listBox;
            WriteKeywordProperty("notselectable", listBox.notselectable != 0);
            WriteKeywordProperty("noscrollbars", listBox.noScrollBars != 0);
            WriteKeywordProperty("usepaging", listBox.usePaging != 0);
            WriteFloatProperty("elementwidth", listBox.elementWidth, 0.0f);
            WriteFloatProperty("elementheight", listBox.elementHeight, 0.0f);
            WriteFloatProperty("feeder", item.special, 0.0f);
            WriteIntProperty("elementtype", listBox.elementStyle, 0);
            WriteColumnProperty(listBox);
            WriteScriptProperty("doubleclick", listBox.onDoubleClick);
            WriteColorProperty("selectBorder", listBox.selectBorder, COLOR_0000);
            WriteColorProperty("disableColor", listBox.disableColor, COLOR_0000);
            WriteMaterialProperty("selectIcon", listBox.selectIcon);
        }

        void WriteDvarFloatProperty(const itemDef_s& item, const editFieldDef_s& editField) const
        {
            if (!item.dvar)
                return;

            Indent();
            WriteKey("dvarFloat");
            WriteEscapedString(item.dvar);
            m_stream << " " << editField.defVal << " " << editField.minVal << " " << editField.maxVal << "\n";
        }

        void WriteEditFieldProperties(const itemDef_s& item) const
        {
            switch (item.type)
            {
            case ITEM_TYPE_TEXT:
            case ITEM_TYPE_EDITFIELD:
            case ITEM_TYPE_NUMERICFIELD:
            case ITEM_TYPE_SLIDER:
            case ITEM_TYPE_YESNO:
            case ITEM_TYPE_BIND:
            case ITEM_TYPE_VALIDFILEFIELD:
            case ITEM_TYPE_DECIMALFIELD:
            case ITEM_TYPE_UPREDITFIELD:
                break;

            default:
                return;
            }

            if (!item.typeData.editField)
                return;

            const auto& editField = *item.typeData.editField;
            if (std::fabs(-1.0f - editField.defVal) >= std::numeric_limits<float>::epsilon()
                || std::fabs(-1.0f - editField.minVal) >= std::numeric_limits<float>::epsilon()
                || std::fabs(-1.0f - editField.maxVal) >= std::numeric_limits<float>::epsilon())
            {
                WriteDvarFloatProperty(item, editField);
            }
            else
            {
                WriteDvarProperty(item);
            }

            WriteIntProperty("maxChars", editField.maxChars, 0);
            WriteKeywordProperty("maxCharsGotoNext", editField.maxCharsGotoNext != 0);
            WriteIntProperty("maxPaintChars", editField.maxPaintChars, 0);
        }

        void WriteMultiValueProperty(const multiDef_s& multi) const
        {
            if (multi.count <= 0)
                return;

            Indent();
            WriteKey(multi.strDef ? "dvarStrList" : "dvarFloatList");
            m_stream << "{";
            const auto valueCount = std::min<size_t>(multi.count, std::size(multi.dvarValue));
            for (size_t valueIndex = 0u; valueIndex < valueCount; valueIndex++)
            {
                if (!multi.dvarList[valueIndex] || (multi.strDef && !multi.dvarStr[valueIndex]))
                    continue;

                m_stream << " ";
                WriteEscapedString(multi.dvarList[valueIndex]);
                m_stream << " ";
                if (multi.strDef)
                    WriteEscapedString(multi.dvarStr[valueIndex]);
                else
                    m_stream << multi.dvarValue[valueIndex];
            }
            m_stream << " }\n";
        }

        void WriteMultiProperties(const itemDef_s& item) const
        {
            if (item.type != ITEM_TYPE_MULTI || !item.typeData.multi)
                return;

            WriteDvarProperty(item);
            WriteMultiValueProperty(*item.typeData.multi);
        }

        void WriteLinkerTypeData(const itemDef_s& item) const
        {
            switch (item.type)
            {
            case ITEM_TYPE_BUTTON:
            case ITEM_TYPE_RADIOBUTTON:
            case ITEM_TYPE_CHECKBOX:
            case ITEM_TYPE_COMBO:
            case ITEM_TYPE_MODEL:
            case ITEM_TYPE_OWNERDRAW:
            case ITEM_TYPE_MENUMODEL:
            case ITEM_TYPE_GAME_MESSAGE_WINDOW:
                WriteIntProperty("linkerTypeData", static_cast<int>(item.typeData.linkerAddress), 0);
                break;

            default:
                break;
            }
        }

        void WriteLinkerDynamicFlags(const windowDef_t& window) const
        {
            auto declared = static_cast<unsigned>(WINDOW_FLAG_VISIBLE);
            if (window.foreColor[0] != 1.0f || window.foreColor[1] != 1.0f || window.foreColor[2] != 1.0f || window.foreColor[3] != 1.0f)
                declared |= WINDOW_FLAG_NON_DEFAULT_FORECOLOR;

            WriteIntProperty("linkerDynamicFlags", static_cast<int>(window.dynamicFlags[0] & ~declared), 0);
        }

        void WriteDvarProperty(const itemDef_s& item) const
        {
            if (!item.dvar)
                return;

            Indent();
            WriteKey("dvar");
            WriteEscapedString(item.dvar);
            m_stream << "\n";
        }

        void WriteOtherDvarProperty(const itemDef_s& item) const
        {
            switch (item.type)
            {
            case ITEM_TYPE_TEXT:
            case ITEM_TYPE_EDITFIELD:
            case ITEM_TYPE_NUMERICFIELD:
            case ITEM_TYPE_SLIDER:
            case ITEM_TYPE_YESNO:
            case ITEM_TYPE_BIND:
            case ITEM_TYPE_VALIDFILEFIELD:
            case ITEM_TYPE_DECIMALFIELD:
            case ITEM_TYPE_UPREDITFIELD:
                if (item.typeData.editField)
                    return;
                break;

            case ITEM_TYPE_MULTI:
                if (item.typeData.multi)
                    return;
                break;

            case ITEM_TYPE_DVARENUM:
                return;

            default:
                break;
            }

            WriteDvarProperty(item);
        }

        void WriteEnumDvarProperties(const itemDef_s& item) const
        {
            if (item.type != ITEM_TYPE_DVARENUM)
                return;

            WriteDvarProperty(item);
            WriteStringProperty("dvarEnumList", item.typeData.enumDvarName);
        }

        void WriteItemTextProperty(const char* text) const
        {
            // IW3 distinguishes explicitly empty text from null text, which falls back to the item's dvar.
            if (!text)
                return;

            Indent();
            WriteKey("text");
            WriteEscapedString(text);
            m_stream << "\n";
        }

        void WriteItemTextProperties(const itemDef_s& item) const
        {
            const char* implicitText = nullptr;

            if (item.itemFlags & ITEM_FLAG_SAVE_GAME_INFO)
            {
                WriteKeywordProperty("textsavegame", true);
                implicitText = "savegameinfo";
            }
            if (item.itemFlags & ITEM_FLAG_CINEMATIC_SUBTITLE)
            {
                WriteKeywordProperty("textcinematicsubtitle", true);
                implicitText = "cinematicsubtitle";
            }

            if (!implicitText || (item.text && std::strcmp(item.text, implicitText) != 0))
                WriteItemTextProperty(item.text);
        }

        void WriteItemData(const itemDef_s& item)
        {
            WriteStringProperty("name", item.window.name);
            WriteItemTextProperties(item);
            WriteStringProperty("group", item.window.group);
            WriteRectProperty("rect", item.window.rectClient);
            WriteIntProperty("style", item.window.style, 0);
            WriteKeywordProperty("decoration", item.window.staticFlags & WINDOW_FLAG_DECORATION);
            WriteKeywordProperty("autowrapped", item.window.staticFlags & WINDOW_FLAG_AUTO_WRAPPED);
            WriteKeywordProperty("horizontalscroll", item.window.staticFlags & WINDOW_FLAG_HORIZONTAL_SCROLL);
            const auto ownerDrawOnly = item.type == ITEM_TYPE_OWNERDRAW && item.dataType != ITEM_TYPE_OWNERDRAW;
            if (item.type == ITEM_TYPE_TEXT && item.typeData.editField)
                WriteIntProperty("type", ITEM_TYPE_TEXT, -1);
            else
                WriteIntProperty("type", ownerDrawOnly ? item.dataType : item.type, ITEM_TYPE_TEXT);
            WriteIntProperty("border", item.window.border, 0);
            WriteFloatProperty("borderSize", item.window.borderSize, 0.0f);

            if (HasStatement(item.visibleExp))
                WriteStatementProperty("visible", item.visibleExp, true);
            else if (item.window.dynamicFlags[0] & WINDOW_FLAG_VISIBLE)
                WriteIntProperty("visible", 1, 0);

            if (ownerDrawOnly)
                WriteIntProperty("ownerdraw", item.window.ownerDraw, -1);
            else
                WriteIntProperty("ownerdraw", item.window.ownerDraw, 0);
            WriteFlagsProperty("ownerdrawFlag", item.window.ownerDrawFlags);
            WriteIntProperty("align", item.alignment, 0);
            WriteIntProperty("textalign", item.textAlignMode, 0);
            WriteFloatProperty("textalignx", item.textalignx, 0.0f);
            WriteFloatProperty("textaligny", item.textaligny, 0.0f);
            WriteFloatProperty("textscale", item.textscale, 0.0f);
            WriteIntProperty("textstyle", item.textStyle, 0);
            WriteIntProperty("textfont", item.fontEnum, 0);
            WriteColorProperty("backcolor", item.window.backColor, COLOR_0000);
            WriteColorProperty("forecolor", item.window.foreColor, COLOR_1111);
            WriteColorProperty("bordercolor", item.window.borderColor, COLOR_0000);
            WriteColorProperty("outlinecolor", item.window.outlineColor, COLOR_0000);
            WriteMaterialProperty("background", item.window.background);
            WriteScriptProperty("onFocus", item.onFocus);
            WriteScriptProperty("leaveFocus", item.leaveFocus);
            WriteScriptProperty("mouseEnter", item.mouseEnter);
            WriteScriptProperty("mouseExit", item.mouseExit);
            WriteScriptProperty("mouseEnterText", item.mouseEnterText);
            WriteScriptProperty("mouseExitText", item.mouseExitText);
            WriteScriptProperty("action", item.action);
            WriteScriptProperty("accept", item.onAccept);
            WriteSoundAliasProperty("focusSound", item.focusSound);
            WriteStringProperty("dvarTest", item.dvarTest);

            if (item.dvarFlags & ITEM_DVAR_FLAG_ENABLE)
                WriteMultiTokenStringProperty("enableDvar", item.enableDvar);
            else if (item.dvarFlags & ITEM_DVAR_FLAG_DISABLE)
                WriteMultiTokenStringProperty("disableDvar", item.enableDvar);
            else if (item.dvarFlags & ITEM_DVAR_FLAG_SHOW)
                WriteMultiTokenStringProperty("showDvar", item.enableDvar);
            else if (item.dvarFlags & ITEM_DVAR_FLAG_HIDE)
                WriteMultiTokenStringProperty("hideDvar", item.enableDvar);
            else if (item.dvarFlags & ITEM_DVAR_FLAG_FOCUS)
                WriteMultiTokenStringProperty("focusDvar", item.enableDvar);

            WriteItemKeyHandlers(item.onKey);
            WriteStatementProperty("exp text", item.textExp, false);
            WriteStatementProperty("exp material", item.materialExp, false);
            WriteStatementProperty("exp rect X", item.rectXExp, false);
            WriteStatementProperty("exp rect Y", item.rectYExp, false);
            WriteStatementProperty("exp rect W", item.rectWExp, false);
            WriteStatementProperty("exp rect H", item.rectHExp, false);
            WriteStatementProperty("exp forecolor A", item.forecolorAExp, false);
            WriteIntProperty("gamemsgwindowindex", item.gameMsgWindowIndex, 0);
            WriteIntProperty("gamemsgwindowmode", item.gameMsgWindowMode, 0);
            WriteLinkerTypeData(item);
            WriteLinkerDynamicFlags(item.window);

            WriteListBoxProperties(item);
            WriteEditFieldProperties(item);
            WriteMultiProperties(item);
            WriteEnumDvarProperties(item);
            WriteOtherDvarProperty(item);
        }

        void WriteItemDefs(const itemDef_s* const* items, const size_t itemCount)
        {
            if (!items || itemCount <= 0)
                return;

            for (size_t itemIndex = 0u; itemIndex < itemCount; itemIndex++)
            {
                const auto* item = items[itemIndex];
                if (!item)
                    continue;

                StartItemDefScope();
                WriteItemData(*item);
                EndScope();
            }
        }

        void WriteMenuData(const menuDef_t& menu)
        {
            WriteStringProperty("name", menu.window.name);
            WriteBoolProperty("fullscreen", menu.fullScreen != 0, false);
            WriteKeywordProperty("decoration", menu.window.staticFlags & WINDOW_FLAG_DECORATION);
            WriteRectProperty("rect", menu.window.rect);
            WriteIntProperty("style", menu.window.style, 0);
            WriteIntProperty("border", menu.window.border, 0);
            WriteFloatProperty("borderSize", menu.window.borderSize, 0.0f);
            WriteColorProperty("backcolor", menu.window.backColor, COLOR_0000);
            WriteColorProperty("forecolor", menu.window.foreColor, COLOR_1111);
            WriteColorProperty("bordercolor", menu.window.borderColor, COLOR_0000);
            WriteColorProperty("focuscolor", menu.focusColor, COLOR_0000);
            WriteColorProperty("disablecolor", menu.disableColor, COLOR_0000);
            WriteColorProperty("outlinecolor", menu.window.outlineColor, COLOR_0000);
            WriteMaterialProperty("background", menu.window.background);
            WriteIntProperty("ownerdraw", menu.window.ownerDraw, 0);
            WriteFlagsProperty("ownerdrawFlag", menu.window.ownerDrawFlags);
            WriteKeywordProperty("outOfBoundsClick", menu.window.staticFlags & WINDOW_FLAG_OUT_OF_BOUNDS_CLICK);
            WriteStringProperty("soundLoop", menu.soundName);
            WriteKeywordProperty("popup", menu.window.staticFlags & WINDOW_FLAG_POPUP);
            WriteFloatProperty("fadeClamp", menu.fadeClamp, 0.0f);
            WriteIntProperty("fadeCycle", menu.fadeCycle, 0);

            if (menu.itemCount > 0 && menu.items && menu.items[0] && menu.items[0]->parent != 0u)
                WriteIntProperty("linkerAddress", static_cast<int>(menu.items[0]->parent), 0);
            WriteLinkerDynamicFlags(menu.window);
            WriteFloatProperty("fadeAmount", menu.fadeAmount, 0.0f);
            WriteFloatProperty("fadeInAmount", menu.fadeInAmount, 0.0f);
            WriteFloatProperty("blurWorld", menu.blurRadius, 0.0f);
            WriteKeywordProperty("legacySplitScreenScale", menu.window.staticFlags & WINDOW_FLAG_LEGACY_SPLIT_SCREEN_SCALE);
            WriteKeywordProperty("hiddenDuringScope", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_SCOPE);
            WriteKeywordProperty("hiddenDuringFlashbang", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_FLASH_BANG);
            WriteKeywordProperty("hiddenDuringUI", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_UI);
            WriteStringProperty("allowedBinding", menu.allowedBinding);

            if (HasStatement(menu.visibleExp))
                WriteStatementProperty("visible", menu.visibleExp, true);
            else if (menu.window.dynamicFlags[0] & WINDOW_FLAG_VISIBLE)
                WriteIntProperty("visible", 1, 0);

            WriteStatementProperty("exp rect X", menu.rectXExp, false);
            WriteStatementProperty("exp rect Y", menu.rectYExp, false);
            WriteScriptProperty("onOpen", menu.onOpen);
            WriteScriptProperty("onClose", menu.onClose);
            WriteScriptProperty("onESC", menu.onESC);
            WriteItemKeyHandlers(menu.onKey);
            WriteItemDefs(menu.items, menu.itemCount);
        }
    };
} // namespace

namespace menu
{
    std::unique_ptr<IWriterIW3> CreateMenuWriterIW3(std::ostream& stream)
    {
        return std::make_unique<MenuWriter>(stream);
    }
} // namespace menu
