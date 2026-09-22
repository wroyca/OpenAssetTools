#pragma once

#include "Game/IW4/IW4.h"
#include "Menu/IMenuWriter.h"
#include "Menu/MenuDumpingZoneState.h"

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace menu
{
    class ExpressionReferencesIW4
    {
    public:
        std::vector<size_t> m_strings;
        std::vector<size_t> m_static_dvars;
    };

    class ExpressionReferenceCollectorIW4
    {
    public:
        void SetSupportingData(const IW4::ExpressionSupportingData* supportingData);

        void Collect(const IW4::Statement_s* statement, ExpressionReferencesIW4& references);
        void Collect(const IW4::MenuEventHandlerSet* eventHandlerSet, ExpressionReferencesIW4& references);
        void Collect(const IW4::ItemKeyHandler* keyHandler, ExpressionReferencesIW4& references);
        void Collect(const IW4::menuDef_t& menu, ExpressionReferencesIW4& references);

    private:
        const IW4::ExpressionSupportingData* m_supporting_data = nullptr;
        const IW4::ExpressionSupportingData* m_string_indices_data = nullptr;
        std::unordered_map<std::string, size_t> m_string_indices;
    };

    class IWriterIW4 : public IWriter
    {
    public:
        virtual void WriteFunctionDef(const std::string& functionName, const IW4::Statement_s* statement) = 0;
        virtual void WriteMenu(const IW4::menuDef_t& menu) = 0;
    };

    std::unique_ptr<IWriterIW4> CreateMenuWriterIW4(std::ostream& stream, MenuDumpingZoneState* zoneState = nullptr);
} // namespace menu
