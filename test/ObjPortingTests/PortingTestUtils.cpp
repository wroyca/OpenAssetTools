#include "PortingTestUtils.h"

#include "Game/SoundTestUtils.h"
#include "IObjLoader.h"
#include "Image/ImageIwdPostProcessor.h"
#include "OatTestPaths.h"
#include "SearchPath/IWD.h"
#include "Sound/SoundIwdPostProcessor.h"
#include "ZoneLoading.h"
#include "ZoneWriting.h"

#include <catch2/catch_test_macros.hpp>
#include <fstream>

namespace porting_test
{
    Destination::Destination(const GameId game, const std::string& zoneName, const bool withIwd)
        : m_zone(std::make_unique<Zone>(zoneName, 0, game, GamePlatform::PC)),
          m_definition_context(m_definition),
          m_creators(*m_zone),
          m_context(*m_zone, &m_creators, &m_ignored)
    {
        IObjLoader::GetObjLoaderForGame(game)->ConfigureCreatorCollection(m_creators, *m_zone, m_search_path, m_gdt);

        if (!withIwd)
            return;

        m_definition.m_name = zoneName;
        m_definition.m_game = game;
        m_definition.m_obj_containers.emplace_back(zoneName, ZoneDefinitionObjContainerType::IWD, 0u, 1000u);
        if (game == GameId::IW3)
            m_creators.AddAssetPostProcessor(std::make_unique<image::GeneratedWaterIwdPostProcessor<IW3::AssetImage, IW3::IMG_CATEGORY_WATER>>(
                m_definition_context, m_search_path, m_context, m_out));
        else
            m_creators.AddAssetPostProcessor(std::make_unique<image::GeneratedWaterIwdPostProcessor<IW4::AssetImage, IW4::IMG_CATEGORY_WATER>>(
                m_definition_context, m_search_path, m_context, m_out));

        if (game == GameId::IW3)
            m_creators.AddAssetPostProcessor(
                std::make_unique<sound::GeneratedStreamIwdPostProcessor<IW3::AssetSound>>(m_definition_context, m_search_path, m_context, m_out));
        else
            m_creators.AddAssetPostProcessor(
                std::make_unique<sound::GeneratedStreamIwdPostProcessor<IW4::AssetSound>>(m_definition_context, m_search_path, m_context, m_out));
    }

    std::unique_ptr<Zone> WriteAndLoad(Destination& destination)
    {
        destination.m_creators.FinalizeZone(destination.m_context);

        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / (destination.m_zone->m_name + ".ff");
        {
            std::ofstream stream(zonePath, std::ios::binary);
            REQUIRE(stream.is_open());
            REQUIRE(ZoneWriting::WriteZone(stream, *destination.m_zone));
        }

        auto loadedZone = ZoneLoading::LoadZone(zonePath.string(), std::nullopt);
        INFO((loadedZone ? std::string() : loadedZone.error()));
        REQUIRE(loadedZone);

        return std::move(*loadedZone);
    }

    std::unique_ptr<ISearchPath> LoadWrittenIwd(const Destination& destination)
    {
        const auto* written = destination.m_out.GetMockedFile(destination.m_zone->m_name + ".iwd");
        REQUIRE(written);

        const auto iwdPath = oat::paths::GetTempDirectory("ObjPortingTests") / (destination.m_zone->m_name + ".iwd");
        {
            std::ofstream stream(iwdPath, std::ios::binary);
            REQUIRE(stream.is_open());
            stream.write(reinterpret_cast<const char*>(written->m_data.data()), static_cast<std::streamsize>(written->m_data.size()));
        }

        auto iwd = iwd::LoadFromFile(iwdPath.string());
        REQUIRE(iwd);
        return iwd;
    }

    std::unique_ptr<Zone> CreateSourceZone(const GameId game, const std::string& zoneName)
    {
        return std::make_unique<Zone>(zoneName, 0, game, GamePlatform::PC);
    }

    XAssetInfoGeneric* AddIW3PhysPreset(Zone& zone, const std::string& name, const float mass, const char* sndAliasPrefix, const bool withSounds)
    {
        if (withSounds && sndAliasPrefix && sndAliasPrefix[0])
        {
            const auto defaultName = std::string(sndAliasPrefix) + "_default";
            if (!zone.m_pools.GetAsset(IW3::ASSET_TYPE_SOUND, defaultName))
                sound_test::AddDefaultSoundList<IW3::snd_alias_list_t>(zone, defaultName);
        }

        auto& memory = zone.Memory();
        auto* preset = memory.Alloc<IW3::PhysPreset>();
        preset->name = memory.Dup(name.c_str());
        preset->type = 3;
        preset->mass = mass;
        preset->bounce = 0.25f;
        preset->friction = 0.5f;
        preset->bulletForceScale = 0.6f;
        preset->explosiveForceScale = 0.18f;
        preset->sndAliasPrefix = sndAliasPrefix ? memory.Dup(sndAliasPrefix) : nullptr;
        preset->piecesSpreadFraction = 0.125f;
        preset->piecesUpwardVelocity = 50.0f;
        preset->tempDefaultToCylinder = true;

        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_PHYSPRESET, name, preset, {}, {}, {});
    }

    XAssetInfoGeneric* AddIW4PhysPreset(
        Zone& zone, const std::string& name, const float mass, const char* sndAliasPrefix, const bool perSurfaceSndAlias, const bool withSounds)
    {
        if (withSounds && sndAliasPrefix && sndAliasPrefix[0])
        {
            const auto defaultName = std::string(sndAliasPrefix) + "_default";
            if (!zone.m_pools.GetAsset(IW4::ASSET_TYPE_SOUND, defaultName))
                sound_test::AddDefaultSoundList<IW4::snd_alias_list_t>(zone, defaultName);
        }

        auto& memory = zone.Memory();
        auto* preset = memory.Alloc<IW4::PhysPreset>();
        preset->name = memory.Dup(name.c_str());
        preset->type = 3;
        preset->mass = mass;
        preset->bounce = 0.25f;
        preset->friction = 0.5f;
        preset->bulletForceScale = 0.6f;
        preset->explosiveForceScale = 0.18f;
        preset->sndAliasPrefix = sndAliasPrefix ? memory.Dup(sndAliasPrefix) : nullptr;
        preset->piecesSpreadFraction = 0.125f;
        preset->piecesUpwardVelocity = 50.0f;
        preset->tempDefaultToCylinder = true;
        preset->perSurfaceSndAlias = perSurfaceSndAlias;

        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_PHYSPRESET, name, preset, {}, {}, {});
    }

    XAssetInfoGeneric* AddIW3PhysPresetReference(Zone& zone, const std::string& name)
    {
        auto& memory = zone.Memory();
        const auto referenceName = "," + name;
        auto* stub = memory.Alloc<IW3::PhysPreset>();
        stub->name = memory.Dup(referenceName.c_str());

        return zone.m_pools.AddAsset(IW3::ASSET_TYPE_PHYSPRESET, referenceName, stub, {}, {}, {});
    }

    XAssetInfoGeneric* AddIW4CarePackageModel(Zone& zone)
    {
        auto& memory = zone.Memory();
        auto* model = memory.Alloc<IW4::XModel>();
        model->name = memory.Dup("com_plasticcase_friendly");

        return zone.m_pools.AddAsset(IW4::ASSET_TYPE_XMODEL, model->name, model, {}, {}, {});
    }
} // namespace porting_test
