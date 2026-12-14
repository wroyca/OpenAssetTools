#pragma once

#include "Asset/GeneratedResources.h"
#include "Image/ImageIwdPostProcessor.h"

#include <algorithm>
#include <format>
#include <string>
#include <unordered_set>

namespace sound
{
    template<AssetDefinition Asset_t> class GeneratedStreamIwdPostProcessor final : public image::AbstractIwdPostProcessor
    {
    public:
        GeneratedStreamIwdPostProcessor(const ZoneDefinitionContext& zoneDefinition,
                                        ISearchPath& searchPath,
                                        ZoneAssetCreationStateContainer& zoneStates,
                                        IOutputPath& outDir)
            : AbstractIwdPostProcessor(zoneDefinition, searchPath, zoneStates, outDir, false)
        {
        }

        [[nodiscard]] asset_type_t GetHandlingAssetType() const override
        {
            return Asset_t::EnumEntry;
        }

        void PostProcessAsset(XAssetInfoGeneric& assetInfo, AssetCreationContext& context) override
        {
            const auto* list = static_cast<const typename Asset_t::Type*>(assetInfo.m_ptr);
            if (!list || assetInfo.IsReference())
                return;

            auto* iwd = IwdForCurrentAsset();
            if (!iwd)
                return;

            for (auto i = 0; i < list->count; i++)
            {
                const auto* soundFile = list->head[i].soundFile;
                if (!soundFile || soundFile->type != decltype(soundFile->type){2} || !soundFile->u.streamSnd.dir || !soundFile->u.streamSnd.name)
                    continue;

                auto path = std::format("sound/{}/{}", soundFile->u.streamSnd.dir, soundFile->u.streamSnd.name);
                std::ranges::replace(path, '\\', '/');
                if (!GetGeneratedResources().Get(path))
                    continue;

                if (m_added.emplace(GeneratedResources::NormalizePath(path)).second)
                    iwd->AddFile(path);
            }
        }

    private:
        std::unordered_set<std::string> m_added;
    };
} // namespace sound
