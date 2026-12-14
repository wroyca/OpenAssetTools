#include "ImageIwdPostProcessor.h"

#include "Image/ImageCommon.h"
#include "Iwd/IwdCreator.h"
#include "SearchPath/SearchPaths.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <format>

namespace image
{
    AbstractIwdPostProcessor::AbstractIwdPostProcessor(const ZoneDefinitionContext& zoneDefinition,
                                                       ISearchPath& searchPath,
                                                       ZoneAssetCreationStateContainer& zoneStates,
                                                       IOutputPath& outDir,
                                                       const bool writesIwds)
        : m_zone_definition(zoneDefinition),
          m_search_path(searchPath),
          m_iwd_creator(zoneStates.GetZoneAssetCreationState<IwdCreator>()),
          m_generated_resources(zoneStates.GetZoneAssetCreationState<GeneratedResources>()),
          m_out_dir(outDir),
          m_writes_iwds(writesIwds),
          m_obj_container_index(0u),
          m_current_iwd(nullptr),
          m_current_iwd_start_index(0u),
          m_current_iwd_end_index(0u)
    {
        FindNextObjContainer();
    }

    bool AbstractIwdPostProcessor::AppliesToZoneDefinition(const ZoneDefinitionContext& zoneDefinition)
    {
        return std::ranges::any_of(zoneDefinition.m_zone_definition.m_obj_containers,
                                   [](const ZoneDefinitionObjContainer& objContainer)
                                   {
                                       return objContainer.m_type == ZoneDefinitionObjContainerType::IWD;
                                   });
    }

    void AbstractIwdPostProcessor::FindNextObjContainer()
    {
        const auto objContainerCount = m_zone_definition.m_zone_definition.m_obj_containers.size();
        while (m_obj_container_index < objContainerCount)
        {
            const auto& objContainer = m_zone_definition.m_zone_definition.m_obj_containers[m_obj_container_index++];

            if (objContainer.m_type != ZoneDefinitionObjContainerType::IWD)
                continue;

            m_current_iwd = m_iwd_creator.GetOrAddIwd(objContainer.m_name);
            m_current_iwd_start_index = objContainer.m_asset_start;
            m_current_iwd_end_index = objContainer.m_asset_end;
            return;
        }

        m_current_iwd = nullptr;
    }

    void AbstractIwdPostProcessor::PostProcessAsset(XAssetInfoGeneric& assetInfo, AssetCreationContext& context)
    {
        if (assetInfo.m_name.empty() || assetInfo.m_name[0] == ',')
            return;

        if (auto* iwd = IwdForCurrentAsset())
            iwd->AddFile(GetFileNameForAsset(assetInfo.m_name, ".iwi"));
    }

    IwdToCreate* AbstractIwdPostProcessor::IwdForCurrentAsset()
    {
        while (m_current_iwd && m_zone_definition.m_asset_index_in_definition >= m_current_iwd_end_index)
            FindNextObjContainer();

        if (m_current_iwd && m_zone_definition.m_asset_index_in_definition >= m_current_iwd_start_index)
            return m_current_iwd;

        return nullptr;
    }

    GeneratedResources& AbstractIwdPostProcessor::GetGeneratedResources() const
    {
        return m_generated_resources;
    }

    void AbstractIwdPostProcessor::FinalizeZone(AssetCreationContext& context)
    {
        if (!m_writes_iwds)
            return;

        auto& zone = context.GetZone();
        if (!m_generated_resources.GetPaths().empty())
        {
            m_search_path.Find(
                SearchPathSearchOptions().IncludeSubdirectories(true),
                [this, &zone](const std::string& path)
                {
                    if (m_generated_resources.Get(path))
                        zone.Invalidate(std::format(
                            R"(Generated resource "{}" of zone "{}" would replace the file "{}")", GeneratedResources::NormalizePath(path), zone.m_name, path));
                });
        }

        if (!zone.IsValid())
        {
            con::error(R"(Not writing the iwds of zone "{}" as it is invalid: {})", zone.m_name, zone.InvalidationReason());
            return;
        }

        SearchPaths searchPaths;
        searchPaths.IncludeSearchPath(&m_generated_resources);
        searchPaths.IncludeSearchPath(&m_search_path);
        m_iwd_creator.Finalize(searchPaths, m_out_dir);
    }
} // namespace image
