#include "FxEffectTransfer.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <span>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::array IW3_ELEM_KINDS{
            FxElemKind::SPRITE_BILLBOARD,
            FxElemKind::SPRITE_ORIENTED,
            FxElemKind::TAIL,
            FxElemKind::TRAIL,
            FxElemKind::CLOUD,
            FxElemKind::MODEL,
            FxElemKind::OMNI_LIGHT,
            FxElemKind::SPOT_LIGHT,
            FxElemKind::SOUND,
            FxElemKind::DECAL,
            FxElemKind::RUNNER,
        };

        constexpr std::array IW4_ELEM_KINDS{
            FxElemKind::SPRITE_BILLBOARD,
            FxElemKind::SPRITE_ORIENTED,
            FxElemKind::TAIL,
            FxElemKind::TRAIL,
            FxElemKind::CLOUD,
            FxElemKind::SPARK_CLOUD,
            FxElemKind::SPARK_FOUNTAIN,
            FxElemKind::MODEL,
            FxElemKind::OMNI_LIGHT,
            FxElemKind::SPOT_LIGHT,
            FxElemKind::SOUND,
            FxElemKind::DECAL,
            FxElemKind::RUNNER,
        };

        static_assert(IW3_ELEM_KINDS.size() == IW3::FX_ELEM_TYPE_COUNT);
        static_assert(IW4_ELEM_KINDS.size() == IW4::FX_ELEM_TYPE_COUNT);
        static_assert(IW3_ELEM_KINDS[IW3::FX_ELEM_TYPE_DECAL] == FxElemKind::DECAL);
        static_assert(IW4_ELEM_KINDS[IW4::FX_ELEM_TYPE_DECAL] == FxElemKind::DECAL);
        static_assert(IW3_ELEM_KINDS[IW3::FX_ELEM_TYPE_RUNNER] == FxElemKind::RUNNER);
        static_assert(IW4_ELEM_KINDS[IW4::FX_ELEM_TYPE_RUNNER] == FxElemKind::RUNNER);
        static_assert(IW4_ELEM_KINDS[IW4::FX_ELEM_TYPE_SPARK_FOUNTAIN] == FxElemKind::SPARK_FOUNTAIN);

        std::span<const FxElemKind> ElemKinds(const GameId game)
        {
            return game == GameId::IW3 ? std::span<const FxElemKind>(IW3_ELEM_KINDS) : std::span<const FxElemKind>(IW4_ELEM_KINDS);
        }

        struct FxElemFlag
        {
            const char* m_name;
            unsigned m_mask;
            bool m_iw3;
            bool m_iw4;
        };

        constexpr std::array FX_ELEM_FLAGS{
            FxElemFlag{.m_name = "spawnRelative",            .m_mask = 0x2u,        .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "spawnFrustumCull",         .m_mask = 0x4u,        .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "runnerUsesRandRot",        .m_mask = 0x8u,        .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "spawn offset",             .m_mask = 0x30u,       .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "run relative to",          .m_mask = 0xc0u,       .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "useCollision",             .m_mask = 0x100u,      .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "dieOnTouch",               .m_mask = 0x200u,      .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "drawPastFog",              .m_mask = 0x400u,      .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "drawWithViewModel",        .m_mask = 0x800u,      .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "blocksSight",              .m_mask = 0x1000u,     .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "drawInThermalOnly",        .m_mask = 0x2000u,     .m_iw3 = false, .m_iw4 = true},
            FxElemFlag{.m_name = "trailOrientByVelocity",    .m_mask = 0x4000u,     .m_iw3 = false, .m_iw4 = true},
            FxElemFlag{.m_name = "emitOrientByElem",         .m_mask = 0x8000u,     .m_iw3 = false, .m_iw4 = true},
            FxElemFlag{.m_name = "local velocity samples",   .m_mask = 0x1000000u,  .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "world velocity samples",   .m_mask = 0x2000000u,  .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "gravity",                  .m_mask = 0x4000000u,  .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "modelUsesPhysics",         .m_mask = 0x8000000u,  .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "nonUniformScale",          .m_mask = 0x10000000u, .m_iw3 = true,  .m_iw4 = true},
            FxElemFlag{.m_name = "cloud shape",              .m_mask = 0x60000000u, .m_iw3 = false, .m_iw4 = true},
            FxElemFlag{.m_name = "fountainDisableCollision", .m_mask = 0x80000000u, .m_iw3 = false, .m_iw4 = true},
        };

        constexpr unsigned SPAWN_OFFSET_MASK = 0x30u;
        constexpr unsigned SPAWN_OFFSET_UNDEFINED = 0x30u;
    } // namespace

    std::optional<FxElemKind> FxElemKindOf(const GameId game, const int elemType)
    {
        const auto kinds = ElemKinds(game);
        if (elemType < 0 || static_cast<std::size_t>(elemType) >= kinds.size())
            return std::nullopt;

        return kinds[static_cast<std::size_t>(elemType)];
    }

    std::optional<int> FxElemTypeOf(const GameId game, const FxElemKind kind)
    {
        const auto kinds = ElemKinds(game);
        const auto found = std::ranges::find(kinds, kind);
        if (found == kinds.end())
            return std::nullopt;

        return static_cast<int>(found - kinds.begin());
    }

    const char* FxElemKindName(const FxElemKind kind)
    {
        switch (kind)
        {
        case FxElemKind::SPRITE_BILLBOARD:
            return "billboard sprite";
        case FxElemKind::SPRITE_ORIENTED:
            return "oriented sprite";
        case FxElemKind::TAIL:
            return "tail";
        case FxElemKind::TRAIL:
            return "trail";
        case FxElemKind::CLOUD:
            return "cloud";
        case FxElemKind::SPARK_CLOUD:
            return "spark cloud";
        case FxElemKind::SPARK_FOUNTAIN:
            return "spark fountain";
        case FxElemKind::MODEL:
            return "model";
        case FxElemKind::OMNI_LIGHT:
            return "omni light";
        case FxElemKind::SPOT_LIGHT:
            return "spot light";
        case FxElemKind::SOUND:
            return "sound";
        case FxElemKind::DECAL:
            return "decal";
        case FxElemKind::RUNNER:
            return "runner";
        }

        return "unknown";
    }

    std::optional<std::string> CheckFxElemKind(const FxElemKind kind, const GameId destinationGame)
    {
        switch (kind)
        {
        case FxElemKind::SPRITE_BILLBOARD:
        case FxElemKind::SPRITE_ORIENTED:
        case FxElemKind::TAIL:
        case FxElemKind::TRAIL:
        case FxElemKind::MODEL:
        case FxElemKind::OMNI_LIGHT:
        case FxElemKind::SPOT_LIGHT:
        case FxElemKind::SOUND:
        case FxElemKind::DECAL:
        case FxElemKind::RUNNER:
        case FxElemKind::CLOUD:
            return std::nullopt;

        case FxElemKind::SPARK_CLOUD:
        case FxElemKind::SPARK_FOUNTAIN:
            if (!FxElemTypeOf(destinationGame, kind))
                return std::format("it is a {} element, which IW3 has no element type for", FxElemKindName(kind));
            return std::format("its {} elements are not converted", FxElemKindName(kind));
        }

        return "its element type is unknown";
    }

    std::expected<int, std::string> TranslateFxElemFlags(const GameId sourceGame, const GameId destinationGame, const int flags)
    {
        const auto source = static_cast<unsigned>(flags);
        auto known = 0u;
        auto translated = 0u;
        for (const auto& flag : FX_ELEM_FLAGS)
        {
            const auto inSource = sourceGame == GameId::IW3 ? flag.m_iw3 : flag.m_iw4;
            if (!inSource)
                continue;
            known |= flag.m_mask;

            const auto bits = source & flag.m_mask;
            if (bits == 0u)
                continue;

            const auto inDestination = destinationGame == GameId::IW3 ? flag.m_iw3 : flag.m_iw4;
            if (!inDestination)
                return std::unexpected(
                    std::format("its element flag {} (0x{:x}) has no {} counterpart", flag.m_name, bits, destinationGame == GameId::IW3 ? "IW3" : "IW4"));

            translated |= bits;
        }

        if ((source & ~known) != 0u)
            return std::unexpected(std::format("its element flags 0x{:x} include bits 0x{:x} neither game is known to read", source, source & ~known));
        if ((source & SPAWN_OFFSET_MASK) == SPAWN_OFFSET_UNDEFINED)
            return std::unexpected(std::format("its element flags 0x{:x} select spawn offset mode 0x30, which is not one of the three modes", source));

        return static_cast<int>(translated);
    }

    std::expected<int, std::string> InverseSplitDistance(const float invSplitDist)
    {
        if (!std::isfinite(invSplitDist) || invSplitDist <= 0.0f)
            return std::unexpected(std::format("its trail split inverse {} is not a positive distance", invSplitDist));

        const auto distance = std::round(1.0 / static_cast<double>(invSplitDist));
        if (distance < 1.0 || distance > static_cast<double>(INT_MAX) || static_cast<float>(1.0 / distance) != invSplitDist)
            return std::unexpected(std::format("its trail split inverse {} is not the inverse of a whole distance, which IW3 trails store", invSplitDist));

        return static_cast<int>(distance);
    }
} // namespace porting::iw3_iw4
