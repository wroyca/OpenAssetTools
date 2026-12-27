#include "NamespaceIsolation.h"

#include "Algorithms/AlgorithmSha256.h"
#include "Game/IGame.h"
#include "Game/IW3/IW3.h"
#include "Game/IW4/IW4.h"
#include "Utils/StringUtils.h"
#include "Zone/Zone.h"

#include <cstring>
#include <format>
#include <type_traits>
#include <vector>

namespace
{
    constexpr std::size_t PRIVATE_NAME_DIGEST_BYTES = 16u;

    template<typename SndCurve_t> bool SameCurve(const SndCurve_t& first, const SndCurve_t& second)
    {
        if (first.knotCount != second.knotCount)
            return false;
        const auto knotCount = static_cast<long long>(first.knotCount);
        if (knotCount < 0 || static_cast<std::size_t>(knotCount) > std::extent_v<decltype(first.knots)>)
            return false;

        return std::memcmp(first.knots, second.knots, sizeof(first.knots[0]) * static_cast<std::size_t>(knotCount)) == 0;
    }
} // namespace

namespace porting
{
    IsolationRule IsolationOf(const NamingPolicy& naming)
    {
        return IsolationRule{.m_max_name_length = naming.m_max_name_length, .m_kept_prefixes = naming.m_kept_prefixes};
    }

    std::string PrivateAssetName(const XAssetInfoGeneric& source, const std::vector<std::string>& keptPrefixes, const std::string& role)
    {
        const auto gameId = source.m_zone ? source.m_zone->m_game_id : GameId::COUNT;
        std::string game = gameId == GameId::COUNT ? "unknown" : IGame::GetGameById(gameId)->GetShortName();
        utils::MakeStringLowerCase(game);

        auto identity =
            std::format("{}\n{}\n{}", source.m_type, source.m_zone ? source.m_zone->m_name : "", XAssetInfoGeneric::NormalizeAssetName(source.m_name));
        if (!role.empty())
            identity += std::format("\n{}", role);
        const auto hash = cryptography::CreateSha256();
        hash->Init();
        hash->Process(identity.data(), identity.size());
        std::vector<std::uint8_t> digest(hash->GetHashSize());
        hash->Finish(digest.data());

        std::string kept;
        for (const auto& prefix : keptPrefixes)
        {
            if (source.m_name.starts_with(prefix) && prefix.size() > kept.size())
                kept = prefix;
        }

        auto name = std::format("{}porting_{}_", kept, game);
        for (auto i = 0uz; i < PRIVATE_NAME_DIGEST_BYTES; i++)
            name += std::format("{:02x}", digest[i]);

        return name;
    }

    bool HaveEquivalentSourceContents(const XAssetInfoGeneric& first, const XAssetInfoGeneric& second)
    {
        if (first.m_type != second.m_type || !first.m_zone || !second.m_zone || first.m_zone->m_game_id != second.m_zone->m_game_id || first.IsReference()
            || second.IsReference() || !first.m_ptr || !second.m_ptr || !first.m_dependencies.empty() || !second.m_dependencies.empty())
            return false;

        if (first.m_ptr == second.m_ptr)
            return true;

        switch (first.m_zone->m_game_id)
        {
        case GameId::IW3:
            if (first.m_type == IW3::ASSET_TYPE_SOUND_CURVE)
                return SameCurve(*static_cast<const IW3::SndCurve*>(first.m_ptr), *static_cast<const IW3::SndCurve*>(second.m_ptr));
            return false;

        case GameId::IW4:
            if (first.m_type == IW4::ASSET_TYPE_SOUND_CURVE)
                return SameCurve(*static_cast<const IW4::SndCurve*>(first.m_ptr), *static_cast<const IW4::SndCurve*>(second.m_ptr));
            return false;

        default:
            return false;
        }
    }
} // namespace porting
