#pragma once

#include "Asset/GeneratedResources.h"
#include "Asset/IAssetPostProcessor.h"
#include "Asset/ZoneDefinitionContext.h"
#include "Iwd/IwdCreator.h"
#include "SearchPath/IOutputPath.h"

namespace image
{
    class AbstractIwdPostProcessor : public IAssetPostProcessor
    {
    public:
        AbstractIwdPostProcessor(const ZoneDefinitionContext& zoneDefinition,
                                 ISearchPath& searchPath,
                                 ZoneAssetCreationStateContainer& zoneStates,
                                 IOutputPath& outDir,
                                 bool writesIwds = true);

        static bool AppliesToZoneDefinition(const ZoneDefinitionContext& zoneDefinition);

        void PostProcessAsset(XAssetInfoGeneric& assetInfo, AssetCreationContext& context) override;
        void FinalizeZone(AssetCreationContext& context) override;

    protected:
        IwdToCreate* IwdForCurrentAsset();
        [[nodiscard]] GeneratedResources& GetGeneratedResources() const;

    private:
        void FindNextObjContainer();

        const ZoneDefinitionContext& m_zone_definition;
        ISearchPath& m_search_path;
        IwdCreator& m_iwd_creator;
        GeneratedResources& m_generated_resources;
        IOutputPath& m_out_dir;
        bool m_writes_iwds;

        unsigned m_obj_container_index;
        IwdToCreate* m_current_iwd;
        unsigned m_current_iwd_start_index;
        unsigned m_current_iwd_end_index;
    };

    template<AssetDefinition Asset_t> class IwdPostProcessor final : public AbstractIwdPostProcessor
    {
    public:
        IwdPostProcessor(const ZoneDefinitionContext& zoneDefinition, ISearchPath& searchPath, ZoneAssetCreationStateContainer& zoneStates, IOutputPath& outDir)
            : AbstractIwdPostProcessor(zoneDefinition, searchPath, zoneStates, outDir)
        {
        }

        [[nodiscard]] asset_type_t GetHandlingAssetType() const override
        {
            return Asset_t::EnumEntry;
        }
    };

    template<AssetDefinition Asset_t, auto WaterCategory> class GeneratedWaterIwdPostProcessor final : public AbstractIwdPostProcessor
    {
    public:
        GeneratedWaterIwdPostProcessor(const ZoneDefinitionContext& zoneDefinition,
                                       ISearchPath& searchPath,
                                       ZoneAssetCreationStateContainer& zoneStates,
                                       IOutputPath& outDir)
            : AbstractIwdPostProcessor(zoneDefinition, searchPath, zoneStates, outDir)
        {
        }

        [[nodiscard]] asset_type_t GetHandlingAssetType() const override
        {
            return Asset_t::EnumEntry;
        }

        void PostProcessAsset(XAssetInfoGeneric& assetInfo, AssetCreationContext& context) override
        {
            const auto* image = static_cast<const typename Asset_t::Type*>(assetInfo.m_ptr);
            if (image && image->category == WaterCategory)
                return;

            AbstractIwdPostProcessor::PostProcessAsset(assetInfo, context);
        }
    };
} // namespace image
