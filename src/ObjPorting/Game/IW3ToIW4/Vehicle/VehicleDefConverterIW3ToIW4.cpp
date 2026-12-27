#include "VehicleDefConverterIW3ToIW4.h"

#include "Game/IW3IW4/VehicleTransfer.h"

#include <format>

namespace porting::iw3_to_iw4
{
    namespace
    {
        std::string_view ContentsOf(const XAssetInfoGeneric& sourceAsset)
        {
            const auto* raw = static_cast<const IW3::RawFile*>(sourceAsset.m_ptr);
            if (!raw || !raw->buffer || raw->len <= 0)
                return {};
            return {raw->buffer, static_cast<std::size_t>(raw->len)};
        }

        constexpr std::array<std::string_view, iw3_iw4::IW3_VEHICLE_SOUND_COUNT> SOUND_KEYS{
            "lowIdleSnd", "highIdleSnd", "lowEngineSnd", "highEngineSnd", "turretSpinSnd", "turretStopSnd"};
    } // namespace

    bool IsVehicleFile(const XAssetInfoGeneric& sourceAsset)
    {
        return sourceAsset.m_type == IW3::ASSET_TYPE_RAWFILE && !sourceAsset.IsReference()
               && iw3_iw4::IsIw3VehicleFile(XAssetInfoGeneric::NormalizeAssetName(sourceAsset.m_name), ContentsOf(sourceAsset));
    }

    std::optional<std::string> VehicleFileRefusal(const XAssetInfoGeneric& sourceAsset)
    {
        if (const auto vehicle = iw3_iw4::TranslateIw3Vehicle(ContentsOf(sourceAsset)); !vehicle)
            return std::format("its vehicle definition can't be converted: {}", vehicle.error());
        return std::nullopt;
    }

    std::string VehicleDefConverterIW3ToIW4::PublicDestinationName(const std::string& sourceName) const
    {
        return iw3_iw4::Iw3VehicleType(XAssetInfoGeneric::NormalizeAssetName(sourceName));
    }

    std::vector<std::pair<asset_type_t, std::string>> VehicleDefConverterIW3ToIW4::NamedDependencies(const XAssetInfoGeneric& sourceAsset) const
    {
        std::vector<std::pair<asset_type_t, std::string>> dependencies;
        const auto vehicle = iw3_iw4::TranslateIw3Vehicle(ContentsOf(sourceAsset));
        if (!vehicle)
            return dependencies;
        if (!vehicle->m_turret_weapon.empty())
            dependencies.emplace_back(IW3::ASSET_TYPE_WEAPON, vehicle->m_turret_weapon);
        for (const auto& sound : vehicle->m_sounds)
        {
            const std::pair<asset_type_t, std::string> named(IW3::ASSET_TYPE_SOUND, sound);
            if (!sound.empty() && std::ranges::find(dependencies, named) == dependencies.end())
                dependencies.emplace_back(named);
        }
        return dependencies;
    }

    std::expected<XAssetInfo<IW4::VehicleDef>*, std::string> VehicleDefConverterIW3ToIW4::ConvertAsset(const XAssetInfo<IW3::RawFile>& sourceAsset,
                                                                                                    ConversionContext& conversion) const
    {
        auto vehicle = iw3_iw4::TranslateIw3Vehicle(ContentsOf(sourceAsset));
        if (!vehicle)
            return std::unexpected(std::format("its vehicle definition can't be converted: {}", vehicle.error()));

        for (const auto [low, high] : {std::pair{0uz, 1uz}, std::pair{2uz, 3uz}})
        {
            if (vehicle->m_sounds[low].empty() || vehicle->m_sounds[high].empty())
                continue;
            const auto* lowAsset = conversion.SourceLookup()(IW3::ASSET_TYPE_SOUND, vehicle->m_sounds[low]);
            const auto* highAsset = conversion.SourceLookup()(IW3::ASSET_TYPE_SOUND, vehicle->m_sounds[high]);
            if (!lowAsset || !highAsset || lowAsset->IsReference() || highAsset->IsReference())
                continue;
            if (auto refusal = iw3_iw4::Iw3SoundBlendRefusal(*static_cast<const IW3::snd_alias_list_t*>(lowAsset->m_ptr),
                                                              *static_cast<const IW3::snd_alias_list_t*>(highAsset->m_ptr)))
                return std::unexpected(std::format("its {} and {} can't be blended: {}", SOUND_KEYS[low], SOUND_KEYS[high], *refusal));
        }

        auto& memory = conversion.GetMemory();
        AssetRegistration<IW4::AssetVehicle> registration(conversion.GetDestinationName());
        auto* def = memory.Alloc<IW4::VehicleDef>();
        *def = vehicle->m_def;
        def->name = memory.Dup(conversion.GetDestinationName().c_str());

        def->turretWeaponName = "";
        if (!vehicle->m_turret_weapon.empty())
        {
            auto weaponName = conversion.PortNamedDependency<IW3::AssetWeapon, IW4::AssetWeapon>(vehicle->m_turret_weapon, registration);
            if (!weaponName)
                return std::unexpected(std::format(R"(its turret weapon "{}" could not be ported: {})", vehicle->m_turret_weapon, weaponName.error()));
            auto* weapon = conversion.GetCreationContext().LoadDependency<IW4::AssetWeapon>(*weaponName);
            if (!weapon)
                return std::unexpected(std::format(R"(its turret weapon "{}" could not be loaded)", *weaponName));
            registration.AddDependency(weapon);
            def->turretWeapon = weapon->Asset();
            def->turretWeaponName = memory.Dup(std::format("mp/{}", *weaponName).c_str());
        }

        for (auto index = 0uz; index < iw3_iw4::IW3_VEHICLE_SOUND_COUNT; index++)
        {
            auto& slot = def->*iw3_iw4::IW3_VEHICLE_SOUND_SLOTS[index];
            slot.name = nullptr;
            const auto& alias = vehicle->m_sounds[index];
            if (alias.empty())
                continue;
            auto soundName = conversion.PortNamedDependency<IW3::AssetSound, IW4::AssetSound>(alias, registration);
            if (!soundName)
                return std::unexpected(std::format(R"(its {} "{}" could not be ported: {})", SOUND_KEYS[index], alias, soundName.error()));
            auto* name = memory.Alloc<IW4::snd_alias_list_name>();
            name->soundName = memory.Dup(soundName->c_str());
            slot.name = name;
        }

        registration.SetAsset(def);
        return conversion.GetCreationContext().AddAsset(std::move(registration));
    }
} // namespace porting::iw3_to_iw4
