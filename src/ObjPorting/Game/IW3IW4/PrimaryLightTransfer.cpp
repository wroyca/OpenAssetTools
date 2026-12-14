#include "PrimaryLightTransfer.h"

#include <cmath>
#include <format>
#include <iterator>
#include <limits>

namespace porting::iw3_iw4
{
    namespace
    {
        bool Finite(const float* values, const unsigned count)
        {
            for (auto i = 0u; i < count; i++)
            {
                if (!std::isfinite(values[i]))
                    return false;
            }

            return true;
        }

        std::optional<std::string> CheckLight(const IW3::ComPrimaryLight& light, const unsigned index)
        {
            const auto type = static_cast<unsigned char>(light.type);
            if (type > static_cast<unsigned>(PrimaryLightType::OMNI))
                return std::format("its primary light {} has type {}, which IW3 does not define", index, type);

            const float scalars[]{
                light.radius, light.cosHalfFovOuter, light.cosHalfFovInner, light.cosHalfFovExpanded, light.rotationLimit, light.translationLimit};
            if (!Finite(light.color, 3) || !Finite(light.dir, 3) || !Finite(light.origin, 3) || !Finite(scalars, std::size(scalars)))
                return std::format("its primary light {} has a parameter that is not finite", index);

            for (const auto cosine : {light.cosHalfFovOuter, light.cosHalfFovInner, light.cosHalfFovExpanded})
            {
                if (cosine < -1.0f || cosine > 1.0f)
                    return std::format("its primary light {} has the cone cosine {}, outside -1 to 1", index, cosine);
            }

            if (light.radius < 0.0f)
                return std::format("its primary light {} has the negative radius {}", index, light.radius);

            if (type == static_cast<unsigned>(PrimaryLightType::NONE) && index != 0u)
                return std::format("its primary light {} has type 0, which both engines reserve for primary light 0", index);

            const auto local = type == static_cast<unsigned>(PrimaryLightType::SPOT) || type == static_cast<unsigned>(PrimaryLightType::OMNI);
            if (local && !light.defName)
                return std::format("its primary light {} of type {} has no light definition, and every local light both engines draw has one", index, type);
            if (!local && light.defName)
                return std::format(
                    R"(its primary light {} of type {} names the light definition "{}", and only spot and omni lights use one)", index, type, light.defName);

            return std::nullopt;
        }
    } // namespace

    std::optional<std::string> CheckPrimaryLights(const IW3::ComWorld& world)
    {
        if (world.primaryLightCount == 0u || !world.primaryLights)
            return "it has no primary lights, and both engines reserve primary light 0";
        if (world.primaryLightCount > MAX_PRIMARY_LIGHTS)
            return std::format("it has {} primary lights, and IW4 holds at most {}", world.primaryLightCount, MAX_PRIMARY_LIGHTS);

        auto sunsEnded = false;
        for (auto i = 0u; i < world.primaryLightCount; i++)
        {
            const auto& light = world.primaryLights[i];
            if (auto error = CheckLight(light, i))
                return error;

            const auto type = static_cast<unsigned char>(light.type);
            if (i == 0u)
            {
                if (type != static_cast<unsigned>(PrimaryLightType::NONE))
                    return std::format("its primary light 0 has type {}, and both engines reserve it as the empty light of type 0", type);
                continue;
            }

            if (type == static_cast<unsigned>(PrimaryLightType::SUN))
            {
                if (sunsEnded)
                    return std::format("its primary light {} is a sun after a local light, and both engines take the suns from index 1 on", i);
                continue;
            }

            sunsEnded = true;
        }

        return std::nullopt;
    }

    IsolationRule LightDefIsolation()
    {
        return IsolationRule{.m_max_name_length = std::numeric_limits<std::size_t>::max()};
    }
} // namespace porting::iw3_iw4
