#pragma once

#include "Asset/AssetCreationContext.h"
#include "Asset/ZoneDefinitionContext.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW4/IW4.h"
#include "Gdt/GdtLookup.h"
#include "Porting/DestinationStock.h"
#include "SearchPath/MockOutputPath.h"
#include "SearchPath/MockSearchPath.h"
#include "Zone/Definition/ZoneDefinition.h"
#include "Zone/Zone.h"

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace porting_test
{
    class Destination
    {
    public:
        Destination(GameId game, const std::string& zoneName, bool withIwd = false);

        std::unique_ptr<Zone> m_zone;
        ZoneDefinition m_definition;
        ZoneDefinitionContext m_definition_context;
        MockOutputPath m_out;
        MockSearchPath m_search_path;
        GdtLookup m_gdt;
        IgnoredAssetLookup m_ignored;
        AssetCreatorCollection m_creators;
        AssetCreationContext m_context;
    };

    std::unique_ptr<Zone> WriteAndLoad(Destination& destination);
    std::unique_ptr<ISearchPath> LoadWrittenIwd(const Destination& destination);

    std::unique_ptr<Zone> CreateSourceZone(GameId game, const std::string& zoneName);

    XAssetInfoGeneric* AddIW3PhysPreset(Zone& zone, const std::string& name, float mass, const char* sndAliasPrefix, bool withSounds = true);
    XAssetInfoGeneric*
        AddIW4PhysPreset(Zone& zone, const std::string& name, float mass, const char* sndAliasPrefix, bool perSurfaceSndAlias, bool withSounds = true);
    XAssetInfoGeneric* AddIW3PhysPresetReference(Zone& zone, const std::string& name);
    XAssetInfoGeneric* AddIW4CarePackageModel(Zone& zone);

    inline porting::DestinationStock ComparisonStock(std::vector<const Zone*> zones, ISearchPath* resources = nullptr)
    {
        return porting::DestinationStock(std::move(zones), resources, std::vector<const Zone*>{});
    }

    inline bool SurveyIw4x()
    {
        const auto* value = std::getenv("OAT_SURVEY_IW4X");
        return value && std::string(value) == "1";
    }

    inline porting::DestinationStock SurveyStock(const porting::DestinationStock& stock)
    {
        return SurveyIw4x() ? stock.WithCapabilities(porting::iw3_iw4::Iw4xRuntimeCapabilities()) : stock;
    }
} // namespace porting_test
