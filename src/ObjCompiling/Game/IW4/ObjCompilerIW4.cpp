#include "ObjCompilerIW4.h"

#include "Game/IW4/Font/FontCompilerIW4.h"
#include "Game/IW4/IW4.h"
#include "Game/IW4/Techset/TechniqueCompilerIW4.h"
#include "Game/IW4/Techset/TechsetCompilerIW4.h"
#include "Game/IW4/Techset/VertexDeclCompilerIW4.h"
#include "Image/ImageIwdPostProcessor.h"
#include "Sound/SoundIwdPostProcessor.h"

#include <memory>

using namespace IW4;

namespace
{
    void ConfigureCompilers(AssetCreatorCollection& collection, Zone& zone, ISearchPath& searchPath)
    {
        auto& memory = zone.Memory();

        collection.AddAssetCreator(techset::CreateVertexDeclCompilerIW4(memory));
        collection.AddAssetCreator(techset::CreateTechsetCompilerIW4(memory, searchPath));
        collection.AddAssetCreator(font::CreateCompilerIW4(memory, searchPath));

        collection.AddSubAssetCreator(techset::CreateTechniqueCompilerIW4(memory, zone, searchPath));
    }

    void ConfigurePostProcessors(AssetCreatorCollection& collection,
                                 const ZoneDefinitionContext& zoneDefinition,
                                 ISearchPath& searchPath,
                                 ZoneAssetCreationStateContainer& zoneStates,
                                 IOutputPath& outDir)
    {
        if (image::IwdPostProcessor<AssetImage>::AppliesToZoneDefinition(zoneDefinition))
        {
            collection.AddAssetPostProcessor(
                std::make_unique<image::GeneratedWaterIwdPostProcessor<AssetImage, IMG_CATEGORY_WATER>>(zoneDefinition, searchPath, zoneStates, outDir));
            collection.AddAssetPostProcessor(
                std::make_unique<sound::GeneratedStreamIwdPostProcessor<AssetSound>>(zoneDefinition, searchPath, zoneStates, outDir));
        }
    }
} // namespace

namespace IW4
{
    void ObjCompiler::ConfigureCreatorCollection(AssetCreatorCollection& collection,
                                                 Zone& zone,
                                                 const ZoneDefinitionContext& zoneDefinition,
                                                 ISearchPath& searchPath,
                                                 [[maybe_unused]] IGdtQueryable& gdt,
                                                 ZoneAssetCreationStateContainer& zoneStates,
                                                 IOutputPath& outDir,
                                                 [[maybe_unused]] IOutputPath& cacheDir) const
    {
        ConfigureCompilers(collection, zone, searchPath);
        ConfigurePostProcessors(collection, zoneDefinition, searchPath, zoneStates, outDir);
    }
} // namespace IW4
