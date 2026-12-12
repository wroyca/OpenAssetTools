#pragma once

#include "Dumping/IZoneAssetDumperState.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace techset
{
    class TechniqueDumpingZoneState final : public IZoneAssetDumperState
    {
    public:
        bool ShouldDumpTechnique(const void* technique);

        [[nodiscard]] bool HasTechniqueFileNames() const;
        void SetTechniqueFileNames(std::unordered_map<const void*, std::string> fileNames);
        [[nodiscard]] std::string GetTechniqueFileName(const void* technique, const std::string& name) const;

    private:
        std::unordered_set<const void*> m_dumped_techniques;
        bool m_has_technique_file_names = false;
        std::unordered_map<const void*, std::string> m_technique_file_names;
    };
} // namespace techset
