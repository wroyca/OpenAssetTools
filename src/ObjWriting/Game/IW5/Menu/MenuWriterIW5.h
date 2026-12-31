#pragma once

#include "Game/IW5/IW5.h"
#include "Menu/IMenuWriter.h"
#include "Menu/MenuDumpingZoneState.h"

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace menu
{
    class ExpressionReferencesIW5
    {
    public:
        std::vector<size_t> m_strings;
        std::vector<size_t> m_static_dvars;
    };

    class ExpressionReferenceCollectorIW5
    {
    public:
        void SetSupportingData(const IW5::ExpressionSupportingData* supportingData);

        void Collect(const IW5::Statement_s* statement, ExpressionReferencesIW5& references);
        void Collect(const IW5::MenuEventHandlerSet* eventHandlerSet, ExpressionReferencesIW5& references);
        void Collect(const IW5::ItemKeyHandler* keyHandler, ExpressionReferencesIW5& references);
        void Collect(const IW5::menuDef_t& menu, ExpressionReferencesIW5& references);

    private:
        const IW5::ExpressionSupportingData* m_supporting_data = nullptr;
        const IW5::ExpressionSupportingData* m_string_indices_data = nullptr;
        std::unordered_map<std::string, size_t> m_string_indices;
    };

    class IWriterIW5 : public IWriter
    {
    public:
        virtual void WriteFunctionDef(const std::string& functionName, const IW5::Statement_s* statement) = 0;
        virtual void WriteMenu(const IW5::menuDef_t& menu) = 0;
    };

    std::unique_ptr<IWriterIW5> CreateMenuWriterIW5(std::ostream& stream, MenuDumpingZoneState* zoneState = nullptr);
} // namespace menu
