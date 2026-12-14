#include "LoaderFxEffectDefIW4.h"

#include "FX/FxCommon.h"
#include "Game/IW4/FX/EfxIW4.h"
#include "Pool/GlobalAssetPool.h"
#include "Utils/Logging/Log.h"

#include <algorithm>
#include <format>
#include <stdexcept>

using namespace IW4;

namespace
{
    class EffectError : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    class LoaderFxEffectDef final : public AssetCreator<AssetFx>
    {
    public:
        LoaderFxEffectDef(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto file = m_search_path.Open(fx::GetEfxFileNameForAssetName(assetName));
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            efx::Effect effect;
            std::string error;
            if (!efx::Parse(*file.m_stream, effect, error))
            {
                con::error("Failed to parse effect \"{}\": {}", assetName, error);
                return AssetCreationResult::Failure();
            }

            auto* effectDef = m_memory.Alloc<FxEffectDef>();
            AssetRegistration<AssetFx> registration(assetName, effectDef);

            try
            {
                ResolveRuntimeOrder(effect, context, registration);

                std::vector<std::string> emittedNames;
                for (const auto& elem : effect.elems)
                {
                    if (!elem.emission.empty() && std::ranges::find(emittedNames, elem.emission) == emittedNames.end())
                        emittedNames.emplace_back(elem.emission);
                }

                std::vector<std::pair<std::string, const FxEffectDef*>> emitted;
                for (const auto& name : emittedNames)
                    emitted.emplace_back(name, LoadEmitted(name, context, registration));

                efx::Convert(effect,
                             m_memory.Dup(assetName.c_str()),
                             *effectDef,
                             m_memory,
                             [&emitted](const std::string& name) -> const FxEffectDef*
                             {
                                 for (const auto& [emittedName, source] : emitted)
                                 {
                                     if (emittedName == name)
                                         return source;
                                 }

                                 throw EffectError(std::format("failed to load emitted effect \"{}\"", name));
                             });
            }
            catch (const EffectError& e)
            {
                con::error("Failed to load effect \"{}\": {}", assetName, e.what());
                return AssetCreationResult::Failure();
            }

            return AssetCreationResult::Success(context.AddAsset(std::move(registration)));
        }

    private:
        static void ResolveRuntimeOrder(efx::Effect& effect, AssetCreationContext& context, AssetRegistration<AssetFx>& registration, const bool oneShotOnly = false)
        {
            for (const auto looping : {true, false})
            {
                if (looping && oneShotOnly)
                    continue;

                for (auto& elem : effect.elems)
                {
                    const auto state = elem.editorFlags & (efx::ED_LOOPING | efx::ED_DISABLED);
                    if (state == (looping ? efx::ED_LOOPING : 0u))
                        Resolve(elem, context, registration);
                }
            }
        }

        const FxEffectDef* LoadEmitted(const std::string& name, AssetCreationContext& context, AssetRegistration<AssetFx>& registration)
        {
            const auto file = m_search_path.Open(fx::GetEfxFileNameForAssetName(name));
            if (!file.IsOpen())
            {
                if (const auto* pools = GameGlobalAssetPools::GetGlobalPoolsForGame(GameId::IW4))
                {
                    const auto* info = pools->GetAsset<AssetFx>(name);
                    if (info && info->Asset() && !info->IsReference())
                        return info->Asset();
                }

                auto* emitted = context.LoadDependency<AssetFx>(name);
                if (!emitted)
                    throw EffectError(std::format("failed to load emitted effect \"{}\"", name));

                return emitted->Asset();
            }

            efx::Effect effect;
            std::string error;
            if (!efx::Parse(*file.m_stream, effect, error))
                throw EffectError(std::format("failed to parse emitted effect \"{}\": {}", name, error));

            ResolveRuntimeOrder(effect, context, registration, true);

            auto* source = m_memory.Alloc<FxEffectDef>();
            efx::Convert(effect,
                         m_memory.Dup(name.c_str()),
                         *source,
                         m_memory,
                         [](const std::string&) -> const FxEffectDef*
                         {
                             return nullptr;
                         });
            return source;
        }

        static Material* LoadMaterial(const std::string& name, AssetCreationContext& context, AssetRegistration<AssetFx>& registration, efx::Visual* atlasVisual = nullptr)
        {
            auto* material = context.LoadDependency<AssetMaterial>(name);
            if (!material)
                throw EffectError(std::format("failed to load material \"{}\"", name));

            registration.AddDependency(material);
            if (atlasVisual && material->IsReference())
            {
                atlasVisual->atlasMaterial = ResolveReference(name);
                atlasVisual->atlasUnknown = atlasVisual->atlasMaterial == nullptr;
            }

            return material->Asset();
        }

        static const Material* ResolveReference(const std::string& name)
        {
            const auto* pools = GameGlobalAssetPools::GetGlobalPoolsForGame(GameId::IW4);
            if (!pools)
                return nullptr;

            const auto* info = pools->GetAsset<AssetMaterial>(name);
            if (!info || info->IsReference())
                return nullptr;

            return info->Asset();
        }

        static void Reference(
            const bool used, const std::string& name, AssetCreationContext& context, AssetRegistration<AssetFx>& registration)
        {
            if (used && !name.empty())
                registration.AddIndirectAssetReference(context.LoadIndirectAssetReference<AssetFx>(name));
        }

        static void Resolve(efx::Elem& elem, AssetCreationContext& context, AssetRegistration<AssetFx>& registration)
        {
            Reference(elem.editorFlags & efx::ED_PLAY_ON_TOUCH, elem.fxOnImpact, context, registration);
            Reference(elem.editorFlags & efx::ED_PLAY_ON_DEATH, elem.fxOnDeath, context, registration);
            Reference(elem.editorFlags & efx::ED_PLAY_ON_RUN, elem.emission, context, registration);

            for (auto& visual : elem.visuals)
            {
                switch (elem.elemType)
                {
                case FX_ELEM_TYPE_SPRITE_BILLBOARD:
                case FX_ELEM_TYPE_SPRITE_ORIENTED:
                case FX_ELEM_TYPE_TAIL:
                case FX_ELEM_TYPE_TRAIL:
                case FX_ELEM_TYPE_CLOUD:
                case FX_ELEM_TYPE_SPARK_CLOUD:
                case FX_ELEM_TYPE_SPARK_FOUNTAIN:
                    visual.asset = LoadMaterial(efx::VisualMaterialName(visual.name), context, registration, &visual);
                    break;
                case FX_ELEM_TYPE_DECAL:
                    visual.marks[0] = LoadMaterial(efx::MarkMaterialName("mc", visual.name), context, registration, &visual);
                    visual.marks[1] = LoadMaterial(efx::MarkMaterialName("wc", visual.name), context, registration);
                    break;
                case FX_ELEM_TYPE_MODEL:
                {
                    auto* model = context.LoadDependency<AssetXModel>(visual.name);
                    if (!model)
                        throw EffectError(std::format("failed to load xmodel \"{}\"", visual.name));

                    registration.AddDependency(model);
                    visual.asset = model->Asset();
                    break;
                }
                case FX_ELEM_TYPE_RUNNER:
                    registration.AddIndirectAssetReference(context.LoadIndirectAssetReference<AssetFx>(visual.name));
                    break;
                default:
                    break;
                }
            }

        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
    };
} // namespace

namespace fx
{
    std::unique_ptr<AssetCreator<AssetFx>> CreateEffectDefLoaderIW4(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<LoaderFxEffectDef>(memory, searchPath);
    }
} // namespace fx
