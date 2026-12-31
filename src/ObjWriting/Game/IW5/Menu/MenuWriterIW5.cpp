#include "MenuWriterIW5.h"

#include "Game/IW5/MenuConstantsIW5.h"
#include "Menu/AbstractMenuWriter.h"
#include "ObjWriting.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace IW5;

namespace
{
    // Set this to true to skip interpretative expression dumping
    constexpr auto DUMP_NAIVE = false;

    size_t FindStatementClosingParenthesis(const Statement_s& statement, const size_t openingParenthesisPosition)
    {
        assert(statement.numEntries >= 0);
        assert(openingParenthesisPosition < static_cast<size_t>(statement.numEntries));

        const auto statementEnd = static_cast<size_t>(statement.numEntries);

        // The openingParenthesisPosition does not necessarily point to an actual opening parenthesis operator. That's fine though.
        // We will pretend it does since the game does sometimes leave out opening parenthesis from the entries.
        auto currentParenthesisDepth = 1;
        for (auto currentSearchPosition = openingParenthesisPosition + 1; currentSearchPosition < statementEnd; currentSearchPosition++)
        {
            const auto& expEntry = statement.entries[currentSearchPosition];
            if (expEntry.type != EET_OPERATOR)
                continue;

            // Any function means a "left out" left paren
            if (expEntry.data.op == OP_LEFTPAREN || expEntry.data.op >= OP_COUNT)
            {
                currentParenthesisDepth++;
            }
            else if (expEntry.data.op == OP_RIGHTPAREN)
            {
                if (currentParenthesisDepth > 0)
                    currentParenthesisDepth--;
                if (currentParenthesisDepth == 0)
                    return currentSearchPosition;
            }
        }

        return statementEnd;
    }
} // namespace

namespace
{
    class MenuWriter final : public menu::AbstractBaseWriter, public menu::IWriterIW5
    {
        menu::MenuDumpingZoneState* m_zone_state;
        menu::ExpressionReferenceCollectorIW5 m_collector;

        using ExpressionReferences = menu::ExpressionReferencesIW5;

        struct ItemWritingStep
        {
            std::function<void()> m_write;
            ExpressionReferences m_references;
        };

    public:
        MenuWriter(std::ostream& stream, menu::MenuDumpingZoneState* zoneState)
            : AbstractBaseWriter(stream),
              m_zone_state(zoneState)
        {
        }

        void WriteFunctionDef(const std::string& functionName, const Statement_s* statement) override
        {
            StartFunctionDefScope();

            WriteStringProperty("name", functionName);
            WriteStatementProperty("value", statement, false);

            ExpressionReferences references;
            m_collector.Collect(statement, references);
            RegisterReferences(references);

            EndScope();
        }

        void WriteMenu(const menuDef_t& menu) override
        {
            m_collector.SetSupportingData(menu.data ? menu.data->expressionData : nullptr);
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
        static bool HasStatement(const Statement_s* statement)
        {
            return statement && statement->numEntries > 0 && statement->entries;
        }

        void WriteStatementNaive(const Statement_s& statement) const
        {
            const auto entryCount = static_cast<unsigned>(statement.numEntries);

            const auto missingClosingParenthesis = statement.numEntries > 0 && statement.entries[0].type == EET_OPERATOR
                                                   && statement.entries[0].data.op == OP_LEFTPAREN
                                                   && FindStatementClosingParenthesis(statement, 0) >= static_cast<size_t>(statement.numEntries);

            for (auto i = 0uz; i < entryCount; i++)
            {
                const auto& entry = statement.entries[i];
                if (entry.type == EET_OPERAND)
                {
                    size_t pos = i;
                    bool discard = false;
                    WriteStatementOperand(statement, pos, discard);
                }
                else if (entry.data.op >= EXP_FUNC_STATIC_DVAR_INT && entry.data.op <= EXP_FUNC_STATIC_DVAR_STRING)
                {
                    switch (entry.data.op)
                    {
                    case EXP_FUNC_STATIC_DVAR_INT:
                        m_stream << "dvarint";
                        break;

                    case EXP_FUNC_STATIC_DVAR_BOOL:
                        m_stream << "dvarbool";
                        break;

                    case EXP_FUNC_STATIC_DVAR_FLOAT:
                        m_stream << "dvarfloat";
                        break;

                    case EXP_FUNC_STATIC_DVAR_STRING:
                        m_stream << "dvarstring";
                        break;

                    default:
                        break;
                    }

                    // Functions do not have opening parenthesis in the entries. We can just pretend they do though
                    const auto closingParenPos = FindStatementClosingParenthesis(statement, i);
                    m_stream << "(";

                    if (closingParenPos - i + 1u >= 1u)
                    {
                        const auto& staticDvarEntry = statement.entries[i + 1u];
                        if (staticDvarEntry.type == EET_OPERAND && staticDvarEntry.data.operand.dataType == VAL_INT)
                        {
                            if (statement.supportingData && statement.supportingData->staticDvarList.staticDvars
                                && staticDvarEntry.data.operand.internals.intVal >= 0
                                && staticDvarEntry.data.operand.internals.intVal < statement.supportingData->staticDvarList.numStaticDvars)
                            {
                                const auto* staticDvar = statement.supportingData->staticDvarList.staticDvars[staticDvarEntry.data.operand.internals.intVal];
                                if (staticDvar && staticDvar->dvarName)
                                    m_stream << staticDvar->dvarName;
                            }
                            else
                            {
                                m_stream << "#INVALID_DVAR_INDEX";
                            }
                        }
                        else
                        {
                            m_stream << "#INVALID_DVAR_OPERAND";
                        }
                    }

                    m_stream << ")";
                    i = closingParenPos;
                }
                else
                {
                    assert(entry.data.op >= 0 && static_cast<unsigned>(entry.data.op) < std::extent_v<decltype(g_expFunctionNames)>);
                    if (entry.data.op >= 0 && static_cast<unsigned>(entry.data.op) < std::extent_v<decltype(g_expFunctionNames)>)
                        m_stream << g_expFunctionNames[entry.data.op];
                    if (entry.data.op >= OP_COUNT)
                        m_stream << "(";
                }
            }
        }

        void WriteStatementOperator(const Statement_s& statement, size_t& currentPos, bool& spaceNext) const
        {
            const auto& expEntry = statement.entries[currentPos];

            if (expEntry.data.op == OP_LEFTPAREN)
            {
                const auto closingParenPos = FindStatementClosingParenthesis(statement, currentPos);

                if (closingParenPos == currentPos + 1)
                {
                    m_stream << "()";
                    currentPos = closingParenPos + 1;
                    spaceNext = true;
                    return;
                }

                if (spaceNext)
                    m_stream << " ";

                m_stream << "(";
                WriteStatementEntryRange(statement, currentPos + 1, closingParenPos);
                m_stream << ")";

                currentPos = closingParenPos + 1;
                spaceNext = true;
            }
            else if (expEntry.data.op >= EXP_FUNC_STATIC_DVAR_INT && expEntry.data.op <= EXP_FUNC_STATIC_DVAR_STRING)
            {
                if (spaceNext)
                    m_stream << " ";

                switch (expEntry.data.op)
                {
                case EXP_FUNC_STATIC_DVAR_INT:
                    m_stream << "dvarint";
                    break;

                case EXP_FUNC_STATIC_DVAR_BOOL:
                    m_stream << "dvarbool";
                    break;

                case EXP_FUNC_STATIC_DVAR_FLOAT:
                    m_stream << "dvarfloat";
                    break;

                case EXP_FUNC_STATIC_DVAR_STRING:
                    m_stream << "dvarstring";
                    break;

                default:
                    break;
                }

                // Functions do not have opening parenthesis in the entries. We can just pretend they do though
                const auto closingParenPos = FindStatementClosingParenthesis(statement, currentPos);
                m_stream << "(";

                if (closingParenPos - currentPos + 1 >= 1)
                {
                    const auto& staticDvarEntry = statement.entries[currentPos + 1];
                    if (staticDvarEntry.type == EET_OPERAND && staticDvarEntry.data.operand.dataType == VAL_INT)
                    {
                        if (statement.supportingData && statement.supportingData->staticDvarList.staticDvars
                            && staticDvarEntry.data.operand.internals.intVal >= 0
                            && staticDvarEntry.data.operand.internals.intVal < statement.supportingData->staticDvarList.numStaticDvars)
                        {
                            const auto* staticDvar = statement.supportingData->staticDvarList.staticDvars[staticDvarEntry.data.operand.internals.intVal];
                            if (staticDvar && staticDvar->dvarName)
                                m_stream << staticDvar->dvarName;
                        }
                        else
                        {
                            m_stream << "#INVALID_DVAR_INDEX";
                        }
                    }
                    else
                    {
                        m_stream << "#INVALID_DVAR_OPERAND";
                    }
                }

                m_stream << ")";
                currentPos = closingParenPos + 1;
                spaceNext = true;
            }
            else
            {
                if (spaceNext && expEntry.data.op != OP_COMMA)
                    m_stream << " ";

                if (expEntry.data.op >= 0 && static_cast<unsigned>(expEntry.data.op) < std::extent_v<decltype(g_expFunctionNames)>)
                    m_stream << g_expFunctionNames[expEntry.data.op];
                else
                    con::warn("Menu expression uses operation {}, which has no known name; the dumped menu will not parse", static_cast<int>(expEntry.data.op));

                if (expEntry.data.op >= OP_COUNT)
                {
                    // Functions do not have opening parenthesis in the entries. We can just pretend they do though
                    const auto closingParenPos = FindStatementClosingParenthesis(statement, currentPos);
                    m_stream << "(";
                    WriteStatementFunctionArguments(statement, currentPos + 1, closingParenPos);
                    m_stream << ")";
                    currentPos = closingParenPos + 1;
                }
                else
                    currentPos++;

                spaceNext = expEntry.data.op != OP_NOT;
            }
        }

        void WriteStatementOperandFunction(const Statement_s& statement, const size_t currentPos) const
        {
            const auto& operand = statement.entries[currentPos].data.operand;

            if (!operand.internals.function)
            {
                con::warn("Menu expression has a function operand with no function; the dumped menu will not parse");
                return;
            }

            if (!ObjWriting::Configuration.MenuLegacyMode)
            {
                int functionIndex = -1;
                if (statement.supportingData && statement.supportingData->uifunctions.functions)
                {
                    for (auto supportingFunctionIndex = 0; supportingFunctionIndex < statement.supportingData->uifunctions.totalFunctions;
                         supportingFunctionIndex++)
                    {
                        if (statement.supportingData->uifunctions.functions[supportingFunctionIndex] == operand.internals.function)
                        {
                            functionIndex = supportingFunctionIndex;
                            break;
                        }
                    }
                }

                if (functionIndex >= 0)
                    m_stream << "FUNC_" << functionIndex;
                else
                    m_stream << "INVALID_FUNC";
                m_stream << "()";
            }
            else
            {
                m_stream << "(";
                WriteStatementSkipInitialUnnecessaryParenthesis(*operand.internals.function);
                m_stream << ")";
            }
        }

        void WriteStatementOperand(const Statement_s& statement, size_t& currentPos, bool& spaceNext) const
        {
            const auto& expEntry = statement.entries[currentPos];

            if (spaceNext)
                m_stream << " ";

            const auto& operand = expEntry.data.operand;

            switch (operand.dataType)
            {
            case VAL_FLOAT:
                m_stream << std::format("{}", operand.internals.floatVal);
                break;

            case VAL_INT:
                m_stream << operand.internals.intVal;
                break;

            case VAL_STRING:
                WriteEscapedString(operand.internals.stringVal.string);
                break;

            case VAL_FUNCTION:
                WriteStatementOperandFunction(statement, currentPos);
                break;

            default:
                con::warn("Menu expression operand has unknown data type {}; the dumped menu will not parse", static_cast<int>(operand.dataType));
                break;
            }

            currentPos++;
            spaceNext = true;
        }

        void WriteStatementEntryRange(const Statement_s& statement, const size_t startOffset, const size_t endOffset) const
        {
            assert(startOffset <= endOffset);
            assert(endOffset <= static_cast<size_t>(statement.numEntries));

            auto currentPos = startOffset;
            auto spaceNext = false;
            while (currentPos < endOffset)
            {
                const auto& expEntry = statement.entries[currentPos];

                if (expEntry.type == EET_OPERATOR)
                {
                    WriteStatementOperator(statement, currentPos, spaceNext);
                }
                else
                {
                    WriteStatementOperand(statement, currentPos, spaceNext);
                }
            }
        }

        void WriteStatementFunctionArguments(const Statement_s& statement, const size_t startOffset, const size_t endOffset) const
        {
            WriteStatementEntryRange(statement, startOffset, endOffset);
        }

        void WriteStatement(const Statement_s& statement) const
        {
            if (!statement.entries || statement.numEntries < 0)
                return;

            WriteStatementEntryRange(statement, 0, static_cast<size_t>(statement.numEntries));
        }

        [[nodiscard]] static std::string UnclosedSuffix(const Statement_s& statement)
        {
            auto depth = 0;
            for (auto entryIndex = 0; statement.entries && entryIndex < statement.numEntries; entryIndex++)
            {
                const auto& entry = statement.entries[entryIndex];
                if (entry.type != EET_OPERATOR)
                    continue;

                if (entry.data.op == OP_LEFTPAREN || entry.data.op >= OP_COUNT)
                    depth++;
                else if (entry.data.op == OP_RIGHTPAREN)
                    depth--;
            }

            if (depth <= 1)
                return "";
            if (depth == 2)
                return " unclosed";
            return std::format(" unclosed {}", depth - 1);
        }

        [[nodiscard]] static bool IsWrappedStatement(const Statement_s& statement)
        {
            if (!statement.entries || statement.numEntries < 1 || statement.entries[0].type != EET_OPERATOR || statement.entries[0].data.op != OP_LEFTPAREN)
                return false;

            return FindStatementClosingParenthesis(statement, 0) >= static_cast<size_t>(statement.numEntries) - 1u;
        }

        void WriteStatementSkipInitialUnnecessaryParenthesis(const Statement_s& statement) const
        {
            if (!statement.entries || statement.numEntries < 0)
                return;

            const auto statementEnd = static_cast<size_t>(statement.numEntries);

            if (statement.numEntries >= 1 && statement.entries[0].type == EET_OPERATOR && statement.entries[0].data.op == OP_LEFTPAREN)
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

        void WriteStatementProperty(const std::string& propertyKey, const Statement_s* statement, const bool isBooleanStatement) const
        {
            if (!HasStatement(statement))
                return;

            Indent();
            WriteKey(propertyKey);

            if (isBooleanStatement)
            {
                if constexpr (DUMP_NAIVE)
                {
                    m_stream << "when(";
                    WriteStatementNaive(*statement);
                    m_stream << ");\n";
                }
                else if (IsWrappedStatement(*statement))
                {
                    m_stream << "when(";
                    WriteStatementSkipInitialUnnecessaryParenthesis(*statement);
                    m_stream << ")" << UnclosedSuffix(*statement) << ";\n";
                }
                else
                {
                    m_stream << "when ";
                    WriteStatement(*statement);
                    m_stream << UnclosedSuffix(*statement) << ";\n";
                }
            }
            else
            {
                if constexpr (DUMP_NAIVE)
                    WriteStatementNaive(*statement);
                else
                    WriteStatement(*statement);
                m_stream << UnclosedSuffix(*statement) << ";\n";
            }
        }

        void WriteSetLocalVarData(const std::string& setFunction, const SetLocalVarData* setLocalVarData, const bool terminated) const
        {
            if (!setLocalVarData || !setLocalVarData->expression)
                return;

            Indent();
            m_stream << setFunction << " " << setLocalVarData->localVarName << " ";
            WriteStatement(*setLocalVarData->expression);

            const auto& statement = *setLocalVarData->expression;
            auto depth = 0;
            for (auto entryIndex = 0; statement.entries && entryIndex < statement.numEntries; entryIndex++)
            {
                const auto& entry = statement.entries[entryIndex];
                if (entry.type != EET_OPERATOR)
                    continue;

                if (entry.data.op == OP_LEFTPAREN || entry.data.op >= OP_COUNT)
                    depth++;
                else if (entry.data.op == OP_RIGHTPAREN)
                    depth--;
            }

            m_stream << (depth > 0 || !terminated ? "\n" : ";\n");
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

        void WriteMenuEventHandlerSet(const MenuEventHandlerSet* eventHandlerSet)
        {
            Indent();
            m_stream << "{\n";
            IncIndent();

            for (auto eventHandlerIndex = 0; eventHandlerIndex < eventHandlerSet->eventHandlerCount; eventHandlerIndex++)
            {
                const auto* eventHandler = eventHandlerSet->eventHandlers[eventHandlerIndex];
                if (!eventHandler)
                    continue;

                const auto followedByEmptyScript = eventHandlerIndex + 2 == eventHandlerSet->eventHandlerCount
                                                   && eventHandlerSet->eventHandlers[eventHandlerIndex + 1]
                                                   && eventHandlerSet->eventHandlers[eventHandlerIndex + 1]->eventType == EVENT_UNCONDITIONAL
                                                   && eventHandlerSet->eventHandlers[eventHandlerIndex + 1]->eventData.unconditionalScript
                                                   && !*eventHandlerSet->eventHandlers[eventHandlerIndex + 1]->eventData.unconditionalScript;

                switch (eventHandler->eventType)
                {
                case EVENT_UNCONDITIONAL:
                    WriteUnconditionalScript(eventHandler->eventData.unconditionalScript);
                    break;

                case EVENT_IF:
                    if (!eventHandler->eventData.conditionalScript || !eventHandler->eventData.conditionalScript->eventExpression
                        || !eventHandler->eventData.conditionalScript->eventHandlerSet)
                    {
                        continue;
                    }

                    Indent();
                    m_stream << "if (";
                    WriteStatementSkipInitialUnnecessaryParenthesis(*eventHandler->eventData.conditionalScript->eventExpression);
                    m_stream << ")" << UnclosedSuffix(*eventHandler->eventData.conditionalScript->eventExpression) << "\n";
                    WriteMenuEventHandlerSet(eventHandler->eventData.conditionalScript->eventHandlerSet);
                    break;

                case EVENT_ELSE:
                    if (!eventHandler->eventData.elseScript)
                        continue;

                    Indent();
                    m_stream << "else\n";
                    WriteMenuEventHandlerSet(eventHandler->eventData.elseScript);
                    break;

                case EVENT_SET_LOCAL_VAR_BOOL:
                    WriteSetLocalVarData("setLocalVarBool", eventHandler->eventData.setLocalVarData, !followedByEmptyScript);
                    break;

                case EVENT_SET_LOCAL_VAR_INT:
                    WriteSetLocalVarData("setLocalVarInt", eventHandler->eventData.setLocalVarData, !followedByEmptyScript);
                    break;

                case EVENT_SET_LOCAL_VAR_FLOAT:
                    WriteSetLocalVarData("setLocalVarFloat", eventHandler->eventData.setLocalVarData, !followedByEmptyScript);
                    break;

                case EVENT_SET_LOCAL_VAR_STRING:
                    WriteSetLocalVarData("setLocalVarString", eventHandler->eventData.setLocalVarData, !followedByEmptyScript);
                    break;

                default:
                    break;
                }
            }

            DecIndent();
            Indent();
            m_stream << "}\n";
        }

        void WriteMenuEventHandlerSetProperty(const std::string& propertyKey, const MenuEventHandlerSet* eventHandlerSetValue)
        {
            if (!eventHandlerSetValue)
                return;

            auto groupStart = 0;
            for (auto handlerIndex = 1; handlerIndex <= eventHandlerSetValue->eventHandlerCount; handlerIndex++)
            {
                if (handlerIndex < eventHandlerSetValue->eventHandlerCount)
                {
                    const auto* previous = eventHandlerSetValue->eventHandlers[handlerIndex - 1];
                    const auto* current = eventHandlerSetValue->eventHandlers[handlerIndex];
                    if (!previous || !current || previous->eventType != EVENT_UNCONDITIONAL || current->eventType != EVENT_UNCONDITIONAL)
                        continue;
                }

                MenuEventHandlerSet group{};
                group.eventHandlerCount = handlerIndex - groupStart;
                group.eventHandlers = &eventHandlerSetValue->eventHandlers[groupStart];

                Indent();
                m_stream << propertyKey << "\n";
                WriteMenuEventHandlerSet(&group);

                groupStart = handlerIndex;
            }
        }

        void WriteRectProperty(const std::string& propertyKey, const rectDef_s& rect) const
        {
            Indent();
            WriteKey(propertyKey);
            m_stream << std::format("{} {} {} {} {} {}\n", rect.x, rect.y, rect.w, rect.h, static_cast<int>(rect.horzAlign), static_cast<int>(rect.vertAlign));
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

        void WriteDecodeEffectProperty(const std::string& propertyKey, const itemDef_s& item) const
        {
            if (!item.decayActive)
                return;

            Indent();
            WriteKey(propertyKey);
            m_stream << item.fxLetterTime << " " << item.fxDecayStartTime << " " << item.fxDecayDuration << "\n";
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

                WriteMenuEventHandlerSetProperty(key, current->action);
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

        void WriteFloatExpressionsProperty(const ItemFloatExpression* floatExpressions, int floatExpressionCount) const
        {
            if (!floatExpressions)
                return;

            for (int i = 0; i < floatExpressionCount; i++)
            {
                const auto& floatExpression = floatExpressions[i];

                if (floatExpression.target < 0 || floatExpression.target >= ITEM_FLOATEXP_TGT_COUNT)
                    continue;

                std::string propertyName = std::string("exp ") + floatExpressionTargetBindings[floatExpression.target].name + std::string(" ")
                                           + floatExpressionTargetBindings[floatExpression.target].componentName;

                WriteStatementProperty(propertyName, floatExpression.expression, false);
            }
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

                m_stream << column.xpos << " " << column.ypos << " " << column.width << " " << column.height << " " << column.maxChars << " "
                         << column.alignment << "\n";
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
            WriteMenuEventHandlerSetProperty("doubleclick", listBox.onDoubleClick);
            WriteColorProperty("selectBorder", listBox.selectBorder, COLOR_0000);
            WriteMaterialProperty("selectIcon", listBox.selectIcon);
            WriteStatementProperty("exp elementheight", listBox.elementHeightExp, false);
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

        void WriteDvarFloatProperty(const itemDef_s& item, const editFieldDef_s& editField) const
        {
            if (!item.dvar)
                return;

            Indent();
            WriteKey("dvarFloat");
            WriteEscapedString(item.dvar);
            m_stream << std::format(" {} {} {}\n", editField.stepVal, editField.minVal, editField.maxVal);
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
            case ITEM_TYPE_EMAILFIELD:
            case ITEM_TYPE_PASSWORDFIELD:
            case ITEM_TYPE_DVARENUM:
                return;

            case ITEM_TYPE_MULTI:
                if (item.typeData.multi)
                    return;
                break;

            default:
                break;
            }

            WriteDvarProperty(item);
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
            case ITEM_TYPE_EMAILFIELD:
            case ITEM_TYPE_PASSWORDFIELD:
                break;

            default:
                return;
            }

            if (!item.typeData.editField)
                return;

            const auto& editField = *item.typeData.editField;
            if (std::fabs(-1.0f - editField.stepVal) >= std::numeric_limits<float>::epsilon()
                || std::fabs(-1.0f - editField.minVal) >= std::numeric_limits<float>::epsilon()
                || std::fabs(-1.0f - editField.maxVal) >= std::numeric_limits<float>::epsilon())
            {
                WriteDvarFloatProperty(item, editField);
            }
            else
            {
                WriteDvarProperty(item);
            }
            WriteStringProperty("localvar", item.localVar);
            WriteIntProperty("maxChars", editField.maxChars, 0);
            WriteKeywordProperty("maxCharsGotoNext", editField.maxCharsGotoNext != 0);
            WriteIntProperty("maxPaintChars", editField.maxPaintChars, 0);
        }

        void WriteMultiValueProperty(const multiDef_s& multi) const
        {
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
                    m_stream << std::format("{}", multi.dvarValue[valueIndex]);
            }
            m_stream << " }\n";
        }

        void WriteMultiProperties(const itemDef_s& item) const
        {
            if (item.type != ITEM_TYPE_MULTI || !item.typeData.multi)
                return;

            WriteDvarProperty(item);
            WriteStringProperty("localvar", item.localVar);
            WriteMultiValueProperty(*item.typeData.multi);
        }

        void WriteEnumDvarProperties(const itemDef_s& item) const
        {
            if (item.type != ITEM_TYPE_DVARENUM)
                return;

            WriteDvarProperty(item);
            WriteStringProperty("localvar", item.localVar);
            WriteStringProperty("dvarEnumList", item.typeData.enumDvarName);
        }

        void WriteTickerProperties(const itemDef_s& item) const
        {
            if (item.type != ITEM_TYPE_NEWS_TICKER || !item.typeData.ticker)
                return;

            const auto* newsTickerDef = item.typeData.ticker;
            WriteIntProperty("spacing", newsTickerDef->spacing, 0);
            WriteIntProperty("speed", newsTickerDef->speed, 0);
            WriteIntProperty("newsfeed", newsTickerDef->feedId, 0);
        }

        void WriteItemTextProperty(const char* text) const
        {
            // This distinguishes explicitly empty text from null text, which falls back to the item's dvar.
            if (!text)
                return;

            Indent();
            WriteKey("text");
            WriteEscapedString(text);
            m_stream << "\n";
        }

        void RegisterReferences(const ExpressionReferences& references) const
        {
            if (!m_zone_state)
                return;

            m_zone_state->m_registered_strings.insert(references.m_strings.begin(), references.m_strings.end());
            m_zone_state->m_registered_static_dvars.insert(references.m_static_dvars.begin(), references.m_static_dvars.end());
        }

        [[nodiscard]] std::vector<size_t> OrderItemWritingSteps(const std::vector<ItemWritingStep>& steps) const
        {
            std::vector<size_t> order(steps.size());
            for (auto i = 0uz; i < steps.size(); i++)
                order[i] = i;

            if (!m_zone_state)
                return order;

            std::vector<std::vector<size_t>> successors(steps.size());
            std::vector<size_t> predecessorCount(steps.size());
            const auto addChain = [&steps, &successors, &predecessorCount](const std::set<size_t>& registered, const auto& getReferences)
            {
                std::vector<std::pair<size_t, size_t>> firstNewReferences;
                for (auto i = 0uz; i < steps.size(); i++)
                {
                    std::optional<size_t> firstNew;
                    for (const auto index : getReferences(steps[i].m_references))
                    {
                        if (!registered.contains(index) && (!firstNew || index < *firstNew))
                            firstNew = index;
                    }

                    if (firstNew)
                        firstNewReferences.emplace_back(*firstNew, i);
                }

                std::ranges::sort(firstNewReferences);
                for (auto i = 1uz; i < firstNewReferences.size(); i++)
                {
                    successors[firstNewReferences[i - 1].second].emplace_back(firstNewReferences[i].second);
                    predecessorCount[firstNewReferences[i].second]++;
                }
            };

            addChain(m_zone_state->m_registered_strings,
                     [](const ExpressionReferences& references) -> const std::vector<size_t>&
                     {
                         return references.m_strings;
                     });
            addChain(m_zone_state->m_registered_static_dvars,
                     [](const ExpressionReferences& references) -> const std::vector<size_t>&
                     {
                         return references.m_static_dvars;
                     });

            std::vector<size_t> result;
            std::vector<bool> done(steps.size());
            while (result.size() < steps.size())
            {
                auto next = steps.size();
                for (auto i = 0uz; i < steps.size(); i++)
                {
                    if (!done[i] && predecessorCount[i] == 0u)
                    {
                        next = i;
                        break;
                    }
                }

                if (next == steps.size())
                    return order;

                done[next] = true;
                result.emplace_back(next);
                for (const auto successor : successors[next])
                    predecessorCount[successor]--;
            }

            return result;
        }

        void WriteItemSteps(const itemDef_s& item)
        {
            std::vector<ItemWritingStep> steps;
            const auto addStatementStep = [this, &steps](std::function<void()> write, const Statement_s* statement)
            {
                ItemWritingStep step{.m_write = std::move(write), .m_references = {}};
                m_collector.Collect(statement, step.m_references);
                steps.emplace_back(std::move(step));
            };
            const auto addEventHandlerStep = [this, &steps](const std::string& propertyKey, const MenuEventHandlerSet* eventHandlerSet)
            {
                if (!eventHandlerSet)
                    return;

                ItemWritingStep step{.m_write =
                                         [this, propertyKey, eventHandlerSet]
                                     {
                                         WriteMenuEventHandlerSetProperty(propertyKey, eventHandlerSet);
                                     },
                                     .m_references = {}};
                m_collector.Collect(eventHandlerSet, step.m_references);
                steps.emplace_back(std::move(step));
            };

            addStatementStep(
                [this, &item]
                {
                    if (HasStatement(item.visibleExp))
                        WriteStatementProperty("visible", item.visibleExp, true);
                    else if (item.window.dynamicFlags[0] & WINDOW_FLAG_VISIBLE)
                        WriteIntProperty("visible", 1, 0);
                },
                item.visibleExp);

            for (auto i = 0; item.floatExpressions && i < item.floatExpressionCount; i++)
            {
                const auto* floatExpression = &item.floatExpressions[i];
                addStatementStep(
                    [this, floatExpression]
                    {
                        WriteFloatExpressionsProperty(floatExpression, 1);
                    },
                    floatExpression->expression);
            }

            addStatementStep(
                [this, &item]
                {
                    WriteStatementProperty("exp text", item.textExp, false);
                },
                item.textExp);
            addStatementStep(
                [this, &item]
                {
                    WriteStatementProperty("exp textaligny", item.textAlignYExp, false);
                },
                item.textAlignYExp);
            addStatementStep(
                [this, &item]
                {
                    WriteStatementProperty("exp material", item.materialExp, false);
                },
                item.materialExp);
            addStatementStep(
                [this, &item]
                {
                    WriteStatementProperty("disabled", item.disabledExp, true);
                },
                item.disabledExp);

            addEventHandlerStep("onFocus", item.onFocus);
            addEventHandlerStep("hasFocus", item.hasFocus);
            addEventHandlerStep("leaveFocus", item.leaveFocus);
            addEventHandlerStep("mouseEnter", item.mouseEnter);
            addEventHandlerStep("mouseExit", item.mouseExit);
            addEventHandlerStep("mouseEnterText", item.mouseEnterText);
            addEventHandlerStep("mouseExitText", item.mouseExitText);
            addEventHandlerStep("action", item.action);
            addEventHandlerStep("accept", item.onAccept);

            if (item.onKey)
            {
                ItemWritingStep step{.m_write =
                                         [this, &item]
                                     {
                                         WriteItemKeyHandlers(item.onKey);
                                     },
                                     .m_references = {}};
                m_collector.Collect(item.onKey, step.m_references);
                steps.emplace_back(std::move(step));
            }

            for (const auto index : OrderItemWritingSteps(steps))
                steps[index].m_write();

            for (const auto& step : steps)
                RegisterReferences(step.m_references);
        }

        void WriteItemData(const itemDef_s& item)
        {
            if (item.window.name && item.window.name[0] == '\0')
            {
                Indent();
                WriteKey("name");
                m_stream << "\"\"\n";
            }
            else
                WriteStringProperty("name", item.window.name);
            WriteItemTextProperty(item.text);
            WriteKeywordProperty("textsavegame", item.itemFlags & ITEM_FLAG_SAVE_GAME_INFO);
            WriteKeywordProperty("textcinematicsubtitle", item.itemFlags & ITEM_FLAG_CINEMATIC_SUBTITLE);
            WriteStringProperty("group", item.window.group);
            WriteRectProperty("rect", item.window.rectClient);
            WriteIntProperty("style", item.window.style, 0);
            WriteKeywordProperty("decoration", item.window.staticFlags & WINDOW_FLAG_DECORATION);
            WriteKeywordProperty("autowrapped", item.window.staticFlags & WINDOW_FLAG_AUTO_WRAPPED);
            WriteKeywordProperty("horizontalscroll", item.window.staticFlags & WINDOW_FLAG_HORIZONTAL_SCROLL);
            const auto typeFromOwnerDraw = item.type == ITEM_TYPE_OWNERDRAW && item.dataType != ITEM_TYPE_OWNERDRAW;
            if (item.type == ITEM_TYPE_TEXT && item.typeData.editField)
                WriteIntProperty("type", item.type, ITEM_TYPE_TEXT + 1);
            else if (!typeFromOwnerDraw)
                WriteIntProperty("type", item.type, ITEM_TYPE_TEXT);
            else
                WriteIntProperty("type", item.dataType, ITEM_TYPE_TEXT);
            WriteIntProperty("border", item.window.border, 0);
            WriteFloatProperty("borderSize", item.window.borderSize, 0.0f);

            WriteItemSteps(item);
            WriteIntProperty("ownerdraw", item.window.ownerDraw, typeFromOwnerDraw ? item.window.ownerDraw + 1 : 0);
            WriteFlagsProperty("ownerdrawFlag", item.window.ownerDrawFlags);
            WriteIntProperty("align", item.alignment, 0);
            WriteIntProperty("textalign", item.textAlignMode, 0);
            WriteFloatProperty("textalignx", item.textalignx, 0.0f);
            WriteFloatProperty("textaligny", item.textaligny, 0.0f);
            WriteFloatProperty("textscale", item.textscale, 0.0f);
            WriteIntProperty("textstyle", item.textStyle, 0);
            WriteIntProperty("textfont", item.fontEnum, 0);
            WriteColorProperty("backcolor", item.window.backColor, COLOR_0000);
            constexpr float colorNever[4]{
                std::numeric_limits<float>::quiet_NaN(),
                std::numeric_limits<float>::quiet_NaN(),
                std::numeric_limits<float>::quiet_NaN(),
                std::numeric_limits<float>::quiet_NaN(),
            };
            WriteColorProperty("forecolor", item.window.foreColor, (item.window.dynamicFlags[0] & WINDOW_FLAG_NON_DEFAULT_FORECOLOR) ? colorNever : COLOR_1111);
            WriteColorProperty("bordercolor", item.window.borderColor, COLOR_0000);
            WriteColorProperty("outlinecolor", item.window.outlineColor, COLOR_0000);
            WriteColorProperty("disablecolor", item.window.disableColor, COLOR_0000);
            WriteColorProperty("glowcolor", item.glowColor, COLOR_0000);
            WriteMaterialProperty("background", item.window.background);
            // WriteFloatProperty("special", item.special, 0.0f);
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

            WriteIntProperty("gamemsgwindowindex", item.gameMsgWindowIndex, 0);
            WriteIntProperty("gamemsgwindowmode", item.gameMsgWindowMode, 0);
            WriteDecodeEffectProperty("decodeEffect", item);

            WriteListBoxProperties(item);
            WriteEditFieldProperties(item);
            WriteMultiProperties(item);
            WriteEnumDvarProperties(item);
            WriteOtherDvarProperty(item);
            WriteTickerProperties(item);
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
            WriteBoolProperty("fullscreen", menu.data->fullScreen, false);
            WriteKeywordProperty("screenSpace", menu.window.staticFlags & WINDOW_FLAG_SCREEN_SPACE);
            WriteKeywordProperty("decoration", menu.window.staticFlags & WINDOW_FLAG_DECORATION);
            WriteRectProperty("rect", menu.window.rect);
            WriteIntProperty("style", menu.window.style, 0);
            WriteIntProperty("border", menu.window.border, 0);
            WriteFloatProperty("borderSize", menu.window.borderSize, 0.0f);
            WriteColorProperty("backcolor", menu.window.backColor, COLOR_0000);
            WriteColorProperty("forecolor", menu.window.foreColor, COLOR_1111);
            WriteColorProperty("bordercolor", menu.window.borderColor, COLOR_0000);
            WriteColorProperty("focuscolor", menu.data->focusColor, COLOR_0000);
            WriteColorProperty("outlinecolor", menu.window.outlineColor, COLOR_0000);
            WriteMaterialProperty("background", menu.window.background);
            WriteIntProperty("ownerdraw", menu.window.ownerDraw, 0);
            WriteFlagsProperty("ownerdrawFlag", menu.window.ownerDrawFlags);
            WriteKeywordProperty("outOfBoundsClick", menu.window.staticFlags & WINDOW_FLAG_OUT_OF_BOUNDS_CLICK);
            WriteStringProperty("soundLoop", menu.data->soundName);
            WriteKeywordProperty("popup", menu.window.staticFlags & WINDOW_FLAG_POPUP);
            WriteFloatProperty("fadeClamp", menu.data->fadeClamp, 0.0f);
            WriteIntProperty("fadeCycle", menu.data->fadeCycle, 0);
            WriteFloatProperty("fadeAmount", menu.data->fadeAmount, 0.0f);
            WriteFloatProperty("fadeInAmount", menu.data->fadeInAmount, 0.0f);
            WriteFloatProperty("blurWorld", menu.data->blurRadius, 0.0f);
            WriteKeywordProperty("legacySplitScreenScale", menu.window.staticFlags & WINDOW_FLAG_LEGACY_SPLIT_SCREEN_SCALE);
            WriteKeywordProperty("hiddenDuringScope", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_SCOPE);
            WriteKeywordProperty("hiddenDuringFlashbang", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_FLASH_BANG);
            WriteKeywordProperty("hiddenDuringUI", menu.window.staticFlags & WINDOW_FLAG_HIDDEN_DURING_UI);
            WriteStringProperty("allowedBinding", menu.data->allowedBinding);
            WriteKeywordProperty("textOnlyFocus", menu.window.staticFlags & WINDOW_FLAG_TEXT_ONLY_FOCUS);

            if (HasStatement(menu.data->visibleExp))
                WriteStatementProperty("visible", menu.data->visibleExp, true);
            else if (menu.window.dynamicFlags[0] & WINDOW_FLAG_VISIBLE)
                WriteIntProperty("visible", 1, 0);

            WriteStatementProperty("exp rect X", menu.data->rectXExp, false);
            WriteStatementProperty("exp rect Y", menu.data->rectYExp, false);
            WriteStatementProperty("exp rect W", menu.data->rectWExp, false);
            WriteStatementProperty("exp rect H", menu.data->rectHExp, false);
            WriteStatementProperty("exp openSound", menu.data->openSoundExp, false);
            WriteStatementProperty("exp closeSound", menu.data->closeSoundExp, false);
            WriteStatementProperty("exp soundLoop", menu.data->soundLoopExp, false);
            WriteMenuEventHandlerSetProperty("onOpen", menu.data->onOpen);
            WriteMenuEventHandlerSetProperty("onClose", menu.data->onClose);
            WriteMenuEventHandlerSetProperty("onRequestClose", menu.data->onCloseRequest);
            WriteMenuEventHandlerSetProperty("onESC", menu.data->onESC);

            WriteMenuEventHandlerSetProperty("onFocusDueToClose", menu.data->onFocusDueToClose);
            WriteItemKeyHandlers(menu.data->onKey);

            ExpressionReferences menuReferences;
            const auto& data = *menu.data;
            for (const auto* statement :
                 {data.visibleExp, data.rectXExp, data.rectYExp, data.rectWExp, data.rectHExp, data.openSoundExp, data.closeSoundExp, data.soundLoopExp})
                m_collector.Collect(statement, menuReferences);
            for (const auto* eventHandlerSet : {data.onOpen, data.onClose, data.onCloseRequest, data.onESC, data.onFocusDueToClose})
                m_collector.Collect(eventHandlerSet, menuReferences);
            m_collector.Collect(data.onKey, menuReferences);
            RegisterReferences(menuReferences);
            WriteItemDefs(menu.items, menu.itemCount);
        }
    };
} // namespace

namespace menu
{
    void ExpressionReferenceCollectorIW5::SetSupportingData(const ExpressionSupportingData* supportingData)
    {
        m_supporting_data = supportingData;
    }

    void ExpressionReferenceCollectorIW5::Collect(const Statement_s* statement, ExpressionReferencesIW5& references)
    {
        if (!statement || !statement->entries || statement->numEntries <= 0)
            return;

        const auto* supportingData = statement->supportingData ? statement->supportingData : m_supporting_data;
        if (supportingData && supportingData != m_string_indices_data)
        {
            m_string_indices.clear();
            m_string_indices_data = supportingData;
            for (auto i = 0; i < supportingData->uiStrings.totalStrings; i++)
            {
                if (supportingData->uiStrings.strings[i])
                    m_string_indices.emplace(supportingData->uiStrings.strings[i], static_cast<size_t>(i));
            }
        }

        for (auto i = 0; i < statement->numEntries; i++)
        {
            const auto& entry = statement->entries[i];
            if (entry.type == EET_OPERAND)
            {
                if (entry.data.operand.dataType == VAL_STRING && entry.data.operand.internals.stringVal.string && supportingData)
                {
                    const auto index = m_string_indices.find(entry.data.operand.internals.stringVal.string);
                    if (index != m_string_indices.end())
                        references.m_strings.emplace_back(index->second);
                }

                continue;
            }

            if (entry.data.op >= EXP_FUNC_STATIC_DVAR_INT && entry.data.op <= EXP_FUNC_STATIC_DVAR_STRING && i + 1 < statement->numEntries)
            {
                const auto& dvarEntry = statement->entries[i + 1];
                if (dvarEntry.type == EET_OPERAND && dvarEntry.data.operand.dataType == VAL_INT && dvarEntry.data.operand.internals.intVal >= 0)
                    references.m_static_dvars.emplace_back(static_cast<size_t>(dvarEntry.data.operand.internals.intVal));
            }
        }
    }

    void ExpressionReferenceCollectorIW5::Collect(const MenuEventHandlerSet* eventHandlerSet, ExpressionReferencesIW5& references)
    {
        if (!eventHandlerSet || !eventHandlerSet->eventHandlers)
            return;

        for (auto i = 0; i < eventHandlerSet->eventHandlerCount; i++)
        {
            const auto* eventHandler = eventHandlerSet->eventHandlers[i];
            if (!eventHandler)
                continue;

            switch (eventHandler->eventType)
            {
            case EVENT_IF:
                if (eventHandler->eventData.conditionalScript)
                {
                    Collect(eventHandler->eventData.conditionalScript->eventExpression, references);
                    Collect(eventHandler->eventData.conditionalScript->eventHandlerSet, references);
                }
                break;

            case EVENT_ELSE:
                Collect(eventHandler->eventData.elseScript, references);
                break;

            case EVENT_SET_LOCAL_VAR_BOOL:
            case EVENT_SET_LOCAL_VAR_INT:
            case EVENT_SET_LOCAL_VAR_FLOAT:
            case EVENT_SET_LOCAL_VAR_STRING:
                if (eventHandler->eventData.setLocalVarData)
                    Collect(eventHandler->eventData.setLocalVarData->expression, references);
                break;

            default:
                break;
            }
        }
    }

    void ExpressionReferenceCollectorIW5::Collect(const ItemKeyHandler* keyHandler, ExpressionReferencesIW5& references)
    {
        for (const auto* current = keyHandler; current; current = current->next)
            Collect(current->action, references);
    }

    void ExpressionReferenceCollectorIW5::Collect(const menuDef_t& menu, ExpressionReferencesIW5& references)
    {
        if (!menu.data)
            return;

        const auto& data = *menu.data;
        SetSupportingData(data.expressionData);

        for (const auto* statement :
             {data.visibleExp, data.rectXExp, data.rectYExp, data.rectWExp, data.rectHExp, data.openSoundExp, data.closeSoundExp, data.soundLoopExp})
            Collect(statement, references);
        for (const auto* eventHandlerSet : {data.onOpen, data.onClose, data.onCloseRequest, data.onESC, data.onFocusDueToClose})
            Collect(eventHandlerSet, references);
        Collect(data.onKey, references);

        for (auto itemIndex = 0; menu.items && itemIndex < menu.itemCount; itemIndex++)
        {
            const auto* item = menu.items[itemIndex];
            if (!item)
                continue;

            for (const auto* statement : {item->visibleExp, item->disabledExp, item->textExp, item->textAlignYExp, item->materialExp})
                Collect(statement, references);
            for (auto i = 0; item->floatExpressions && i < item->floatExpressionCount; i++)
                Collect(item->floatExpressions[i].expression, references);
            for (const auto* eventHandlerSet : {item->mouseEnterText,
                                                item->mouseExitText,
                                                item->mouseEnter,
                                                item->mouseExit,
                                                item->action,
                                                item->onAccept,
                                                item->onFocus,
                                                item->hasFocus,
                                                item->leaveFocus})
                Collect(eventHandlerSet, references);
            Collect(item->onKey, references);

            if (item->type == ITEM_TYPE_LISTBOX && item->typeData.listBox)
                Collect(item->typeData.listBox->onDoubleClick, references);
        }
    }
} // namespace menu

namespace menu
{
    std::unique_ptr<IWriterIW5> CreateMenuWriterIW5(std::ostream& stream, MenuDumpingZoneState* zoneState)
    {
        return std::make_unique<MenuWriter>(stream, zoneState);
    }
} // namespace menu
