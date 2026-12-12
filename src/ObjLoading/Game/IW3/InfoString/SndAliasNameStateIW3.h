#pragma once

#include "Asset/IZoneAssetCreationState.h"
#include "Game/IW3/IW3.h"
#include "Utils/MemoryManager.h"

#include <string>
#include <unordered_map>

namespace IW3
{
    class SndAliasNameState final : public IZoneAssetCreationState
    {
    public:
        [[nodiscard]] snd_alias_list_name* Get(MemoryManager& memory, const std::string& soundName)
        {
            const auto existing = m_names.find(soundName);
            if (existing != m_names.end())
                return existing->second;

            auto* name = memory.Alloc<snd_alias_list_name>();
            name->soundName = memory.Dup(soundName.c_str());
            m_names.emplace(soundName, name);
            return name;
        }

        [[nodiscard]] SndAliasCustom* GetBounceSounds(MemoryManager& memory, const std::string& baseName, const char* const* suffixes, const size_t count)
        {
            const auto existing = m_bounce_sounds.find(baseName);
            if (existing != m_bounce_sounds.end())
                return existing->second;

            auto* sounds = memory.Alloc<SndAliasCustom>(count);
            for (auto i = 0uz; i < count; i++)
                sounds[i].name = Get(memory, baseName + suffixes[i]);

            m_bounce_sounds.emplace(baseName, sounds);
            return sounds;
        }

    private:
        std::unordered_map<std::string, snd_alias_list_name*> m_names;
        std::unordered_map<std::string, SndAliasCustom*> m_bounce_sounds;
    };
} // namespace IW3
