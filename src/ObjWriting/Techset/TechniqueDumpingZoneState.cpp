#include "TechniqueDumpingZoneState.h"

#include <utility>

namespace techset
{
    bool TechniqueDumpingZoneState::ShouldDumpTechnique(const void* technique)
    {
        if (m_dumped_techniques.contains(technique))
            return false;

        m_dumped_techniques.emplace(technique);
        return true;
    }

    bool TechniqueDumpingZoneState::HasTechniqueFileNames() const
    {
        return m_has_technique_file_names;
    }

    void TechniqueDumpingZoneState::SetTechniqueFileNames(std::unordered_map<const void*, std::string> fileNames)
    {
        m_technique_file_names = std::move(fileNames);
        m_has_technique_file_names = true;
    }

    std::string TechniqueDumpingZoneState::GetTechniqueFileName(const void* technique, const std::string& name) const
    {
        const auto it = m_technique_file_names.find(technique);
        return it != m_technique_file_names.end() ? it->second : name;
    }
} // namespace techset
