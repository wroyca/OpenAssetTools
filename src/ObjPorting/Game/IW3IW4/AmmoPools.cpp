#include "AmmoPools.h"

#include "Algorithms/AlgorithmSha256.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Pool/XAssetInfo.h"

#include <algorithm>
#include <format>
#include <optional>

namespace
{
    constexpr std::size_t POOL_NAME_DIGEST_BYTES = 16u;

    std::string_view PoolString(const char* name)
    {
        return name ? std::string_view(name) : std::string_view();
    }

    std::string_view WeaponName(const XAssetInfoGeneric& asset)
    {
        const std::string_view name(asset.m_name);
        return name.starts_with(',') ? name.substr(1) : name;
    }

    template<typename Visitor_t> void ForEachSourceWeapon(const std::span<const Zone* const> sourceZones, Visitor_t&& visitor)
    {
        for (const auto* zone : sourceZones)
        {
            if (!zone)
                continue;
            for (const auto* asset : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                if (asset->IsReference() || !asset->Asset() || !asset->Asset()->weapDef)
                    continue;
                visitor(*zone, *asset);
            }
        }
    }

    std::optional<std::string>
        CheckOrderIndependent(const IW4::WeaponCompleteDef& weapon, const std::span<const Zone* const> sourceZones, const porting::iw3_iw4::AmmoPoolKind kind)
    {
        const auto& def = *weapon.weapDef;
        const auto name = PoolString(kind == porting::iw3_iw4::AmmoPoolKind::AMMO ? def.szAmmoName : def.szClipName);
        const auto key = kind == porting::iw3_iw4::AmmoPoolKind::AMMO ? "ammoName" : "clipName";

        if (def.sharedAmmo && name.empty())
            return std::format("its {} is empty while it shares ammunition: IW4 then joins whichever pool without a name registered first", key);

        std::optional<std::string> conflict;
        ForEachSourceWeapon(sourceZones,
                            [&](const Zone& zone, const XAssetInfo<IW4::WeaponCompleteDef>& other)
                            {
                                const auto& otherDef = *other.Asset()->weapDef;
                                if (conflict || &otherDef == &def || otherDef.sharedAmmo == def.sharedAmmo)
                                    return;
                                const auto otherName = PoolString(kind == porting::iw3_iw4::AmmoPoolKind::AMMO ? otherDef.szAmmoName : otherDef.szClipName);
                                if (otherName != name)
                                    return;
                                conflict =
                                    std::format("its {} \"{}\" is also the {} of \"{}\" in zone \"{}\", which {} ammunition: IW4 groups them by the order "
                                                "it registers them",
                                                key,
                                                name,
                                                key,
                                                WeaponName(other),
                                                zone.m_name,
                                                otherDef.sharedAmmo ? "shares" : "doesn't share");
                            });
        return conflict;
    }
} // namespace

namespace porting::iw3_iw4
{
    std::string FoldPoolName(const std::string_view name)
    {
        std::string folded(name);
        for (auto& c : folded)
        {
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        }
        return folded;
    }

    std::string AmmoPoolName(const AmmoPoolScope& scope, const AmmoPoolKind kind, const std::string_view identity)
    {
        auto namespaceZones = scope.m_namespace_zones;
        std::ranges::sort(namespaceZones);

        std::string text = std::format("{}\n{}\n{}\n", scope.m_source_game, scope.m_destination_zone, namespaceZones.size());
        for (const auto& zone : namespaceZones)
            text += std::format("{}\n", zone);
        text += std::format("{}\n{}", AmmoPoolKindName(kind), identity);

        const auto hash = cryptography::CreateSha256();
        hash->Init();
        hash->Process(text.data(), text.size());
        std::vector<std::uint8_t> digest(hash->GetHashSize());
        hash->Finish(digest.data());

        auto name = std::format("porting_{}_{}_", scope.m_source_game, AmmoPoolKindName(kind));
        for (auto i = 0uz; i < POOL_NAME_DIGEST_BYTES; i++)
            name += std::format("{:02x}", digest[i]);
        return name;
    }

    std::expected<std::string, std::string> Iw4DefinitionIdentity(const IW4::WeaponCompleteDef& weapon, const std::span<const Zone* const> sourceZones)
    {
        const Zone* home = nullptr;
        ForEachSourceWeapon(sourceZones,
                            [&](const Zone& zone, const XAssetInfo<IW4::WeaponCompleteDef>& asset)
                            {
                                if (!home && asset.Asset() == &weapon)
                                    home = &zone;
                            });
        if (!home)
            return std::unexpected("it is in no zone of the source scope");

        std::optional<std::string_view> smallest;
        for (const auto* asset : home->m_pools.PoolAssets<IW4::AssetWeapon>())
        {
            if (asset->IsReference() || !asset->Asset() || asset->Asset()->weapDef != weapon.weapDef)
                continue;
            const auto name = WeaponName(*asset);
            if (!smallest || name < *smallest)
                smallest = name;
        }
        return std::format("{}\n{}", home->m_name, *smallest);
    }

    std::expected<Iw4AmmoPools, std::string> Iw4AmmoPoolIdentities(const IW4::WeaponCompleteDef& weapon, const std::span<const Zone* const> sourceZones)
    {
        if (!weapon.weapDef)
            return std::unexpected("it has no weapon definition");
        const auto& def = *weapon.weapDef;

        for (const auto kind : {AmmoPoolKind::AMMO, AmmoPoolKind::CLIP})
        {
            if (auto error = CheckOrderIndependent(weapon, sourceZones, kind))
                return std::unexpected(std::move(*error));
        }

        Iw4AmmoPools identities;
        if (def.sharedAmmo)
        {
            identities.m_ammo = std::format("name\n{}", PoolString(def.szAmmoName));
            identities.m_clip = std::format("name\n{}", PoolString(def.szClipName));
        }
        else
        {
            const auto definition = Iw4DefinitionIdentity(weapon, sourceZones);
            if (!definition)
                return std::unexpected(definition.error());
            identities.m_ammo = std::format("definition\n{}", *definition);
            identities.m_clip = identities.m_ammo;
        }

        const auto cap = PoolString(def.szSharedAmmoCapName);
        if (!cap.empty())
        {
            const auto folded = FoldPoolName(cap);
            std::optional<std::string> conflict;
            ForEachSourceWeapon(
                sourceZones,
                [&](const Zone& zone, const XAssetInfo<IW4::WeaponCompleteDef>& other)
                {
                    const auto& otherDef = *other.Asset()->weapDef;
                    if (conflict || otherDef.iSharedAmmoCap == def.iSharedAmmoCap || FoldPoolName(PoolString(otherDef.szSharedAmmoCapName)) != folded)
                        return;
                    conflict = std::format("its shared ammunition cap \"{}\" of {} is {} in \"{}\" of zone \"{}\": IW4 stops the level when it registers "
                                           "both",
                                           cap,
                                           def.iSharedAmmoCap,
                                           otherDef.iSharedAmmoCap,
                                           WeaponName(other),
                                           zone.m_name);
                });
            if (conflict)
                return std::unexpected(std::move(*conflict));
            identities.m_shared_ammo_cap = std::format("name\n{}", folded);
        }

        return identities;
    }

    std::expected<Iw4AmmoPools, std::string>
        Iw4AmmoPoolNames(const IW4::WeaponCompleteDef& weapon, const std::span<const Zone* const> sourceZones, const AmmoPoolScope& scope)
    {
        const auto identities = Iw4AmmoPoolIdentities(weapon, sourceZones);
        if (!identities)
            return std::unexpected(identities.error());

        Iw4AmmoPools names;
        names.m_ammo = AmmoPoolName(scope, AmmoPoolKind::AMMO, identities->m_ammo);
        names.m_clip = AmmoPoolName(scope, AmmoPoolKind::CLIP, identities->m_clip);
        if (!identities->m_shared_ammo_cap.empty())
            names.m_shared_ammo_cap = AmmoPoolName(scope, AmmoPoolKind::SHARED_AMMO_CAP, identities->m_shared_ammo_cap);
        return names;
    }

    bool IsIw3NeverHeldWithoutPools(const IW3::WeaponDef& weapon)
    {
        const auto weaponClass = DecodeWeaponValue<WeaponClassEncoding>(WeaponGame::IW3, weapon.weapClass);
        return weaponClass && (*weaponClass == WeaponClass::TURRET || *weaponClass == WeaponClass::NON_PLAYER) && PoolString(weapon.szAmmoName).empty() && PoolString(weapon.szClipName).empty()
               && PoolString(weapon.szSharedAmmoCapName).empty();
    }

    std::expected<Iw4AmmoPools, std::string> Iw3AmmoPoolIdentities(const IW3::WeaponDef& weapon, const std::span<const Zone* const> sourceZones)
    {
        const auto ammo = PoolString(weapon.szAmmoName);
        if (ammo.empty() && IsIw3NeverHeldWithoutPools(weapon))
            return Iw4AmmoPools{};
        if (ammo.empty())
            return std::unexpected("its ammunition name is empty: IW3 then counts it as always having ammunition when it picks a weapon to switch to "
                                   "(0x40A8D0), where IW4 counts its ammunition (0x14009BBC0), and the client's weapon cycling, which would have to "
                                   "follow IW3, is neither the server's gameplay nor rendering");

        Iw4AmmoPools identities;
        identities.m_ammo = std::format("name\n{}", ammo);
        identities.m_clip = std::format("name\n{}", PoolString(weapon.szClipName));

        const auto cap = PoolString(weapon.szSharedAmmoCapName);
        if (!cap.empty())
        {
            const auto folded = FoldPoolName(cap);
            for (const auto* zone : sourceZones)
            {
                if (!zone)
                    continue;
                for (const auto* asset : zone->m_pools.PoolAssets<IW3::AssetWeapon>())
                {
                    if (asset->IsReference() || !asset->Asset())
                        continue;
                    const auto& other = *asset->Asset();
                    if (other.iSharedAmmoCap == weapon.iSharedAmmoCap || FoldPoolName(PoolString(other.szSharedAmmoCapName)) != folded)
                        continue;
                    return std::unexpected(
                        std::format("its shared ammunition cap \"{}\" of {} is {} in \"{}\" of zone \"{}\": IW3 and IW4 stop the level when they register "
                                    "both",
                                    cap,
                                    weapon.iSharedAmmoCap,
                                    other.iSharedAmmoCap,
                                    WeaponName(*asset),
                                    zone->m_name));
                }
            }
            identities.m_shared_ammo_cap = std::format("name\n{}", folded);
        }

        return identities;
    }

    std::expected<Iw4AmmoPools, std::string>
        Iw3AmmoPoolNames(const IW3::WeaponDef& weapon, const std::span<const Zone* const> sourceZones, const AmmoPoolScope& scope)
    {
        const auto identities = Iw3AmmoPoolIdentities(weapon, sourceZones);
        if (!identities)
            return std::unexpected(identities.error());

        Iw4AmmoPools names;
        if (identities->m_ammo.empty())
            return names;
        names.m_ammo = AmmoPoolName(scope, AmmoPoolKind::AMMO, identities->m_ammo);
        names.m_clip = AmmoPoolName(scope, AmmoPoolKind::CLIP, identities->m_clip);
        if (!identities->m_shared_ammo_cap.empty())
            names.m_shared_ammo_cap = AmmoPoolName(scope, AmmoPoolKind::SHARED_AMMO_CAP, identities->m_shared_ammo_cap);
        return names;
    }
} // namespace porting::iw3_iw4
