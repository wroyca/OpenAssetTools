#include "VehicleTransfer.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <optional>
#include <vector>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::string_view VEHICLE_DIRECTORY = "vehicles/";
        constexpr std::string_view VEHICLE_HEADER = "VEHICLEFILE";
        constexpr std::size_t IW3_VEHICLE_STRING_CAPACITY = 64u;
        constexpr double IW3_MPH_TO_INCHES_PER_SEC = static_cast<double>(17.6f);
        constexpr float IW3_STEERING_WHEEL_LIMIT = 45.0f;
        constexpr int IW3_VEHICLE_HEALTH = 99999;

        enum class Iw3Field : std::uint8_t
        {
            TYPE,
            QBOOLEAN,
            FLOAT,
            MPH,
            STRING,
        };

        struct Iw3Key
        {
            std::string_view m_name;
            Iw3Field m_field;
        };

        constexpr std::array IW3_VEHICLE_KEYS{
            Iw3Key{"type",                   Iw3Field::TYPE    },
            Iw3Key{"steerWheels",            Iw3Field::QBOOLEAN},
            Iw3Key{"texureScroll",           Iw3Field::QBOOLEAN},
            Iw3Key{"quadBarrel",             Iw3Field::QBOOLEAN},
            Iw3Key{"bulletDamage",           Iw3Field::QBOOLEAN},
            Iw3Key{"armorPiercingDamage",    Iw3Field::QBOOLEAN},
            Iw3Key{"grenadeDamage",          Iw3Field::QBOOLEAN},
            Iw3Key{"projectileDamage",       Iw3Field::QBOOLEAN},
            Iw3Key{"projectileSplashDamage", Iw3Field::QBOOLEAN},
            Iw3Key{"heavyExplosiveDamage",   Iw3Field::QBOOLEAN},
            Iw3Key{"texureScrollScale",      Iw3Field::FLOAT   },
            Iw3Key{"maxSpeed",               Iw3Field::MPH     },
            Iw3Key{"accel",                  Iw3Field::MPH     },
            Iw3Key{"rotRate",                Iw3Field::FLOAT   },
            Iw3Key{"rotAccel",               Iw3Field::FLOAT   },
            Iw3Key{"collisionDamage",        Iw3Field::FLOAT   },
            Iw3Key{"collisionSpeed",         Iw3Field::MPH     },
            Iw3Key{"suspensionTravel",       Iw3Field::FLOAT   },
            Iw3Key{"maxBodyPitch",           Iw3Field::FLOAT   },
            Iw3Key{"maxBodyRoll",            Iw3Field::FLOAT   },
            Iw3Key{"turretWeapon",           Iw3Field::STRING  },
            Iw3Key{"turretHorizSpanLeft",    Iw3Field::FLOAT   },
            Iw3Key{"turretHorizSpanRight",   Iw3Field::FLOAT   },
            Iw3Key{"turretVertSpanUp",       Iw3Field::FLOAT   },
            Iw3Key{"turretVertSpanDown",     Iw3Field::FLOAT   },
            Iw3Key{"turretRotRate",          Iw3Field::FLOAT   },
            Iw3Key{"lowIdleSnd",             Iw3Field::STRING  },
            Iw3Key{"highIdleSnd",            Iw3Field::STRING  },
            Iw3Key{"lowEngineSnd",           Iw3Field::STRING  },
            Iw3Key{"highEngineSnd",          Iw3Field::STRING  },
            Iw3Key{"turretSpinSnd",          Iw3Field::STRING  },
            Iw3Key{"turretStopSnd",          Iw3Field::STRING  },
            Iw3Key{"engineSndSpeed",         Iw3Field::MPH     },
        };

        constexpr std::array<std::string_view, 6> IW3_VEHICLE_TYPES{"4 wheel", "tank", "plane", "boat", "artillery", "helicopter"};

        struct Iw3Value
        {
            int m_int = 0;
            float m_float = 0.0f;
            std::string m_string;
        };

        std::optional<std::string> ParseValue(const Iw3Key& key, const std::string_view text, Iw3Value& value)
        {
            switch (key.m_field)
            {
            case Iw3Field::TYPE:
            {
                const auto type = std::ranges::find(IW3_VEHICLE_TYPES, text);
                if (type == IW3_VEHICLE_TYPES.end())
                    return std::format(R"(its type "{}" is none of the six IW3 reads (0x71CEDC); IW3 stops with an error on it (0x4DEBF0))", text);
                value.m_int = static_cast<int>(type - IW3_VEHICLE_TYPES.begin());
                return std::nullopt;
            }
            case Iw3Field::QBOOLEAN:
            {
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value.m_int);
                if (error != std::errc() || end != text.data() + text.size())
                    return std::format(R"(its {} "{}" is not an integer)", key.m_name, text);
                return std::nullopt;
            }
            case Iw3Field::FLOAT:
            case Iw3Field::MPH:
            {
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value.m_float);
                if (error != std::errc() || end != text.data() + text.size())
                    return std::format(R"(its {} "{}" is not a number)", key.m_name, text);
                if (key.m_field == Iw3Field::MPH)
                    value.m_float = static_cast<float>(static_cast<double>(value.m_float) * IW3_MPH_TO_INCHES_PER_SEC);
                return std::nullopt;
            }
            case Iw3Field::STRING:
                if (text.size() >= IW3_VEHICLE_STRING_CAPACITY)
                    return std::format(R"(its {} "{}" is longer than the {} characters IW3 keeps)", key.m_name, text, IW3_VEHICLE_STRING_CAPACITY - 1u);
                value.m_string = text;
                return std::nullopt;
            }
            return std::format("its {} has no known field type", key.m_name);
        }

        void ApplyUnauthoredProfile(IW4::VehicleDef& def)
        {
            def.useHintString = "";
            def.fakeBodyAccelPitch = 0.2f;
            def.fakeBodyAccelRoll = 0.2f;
            def.fakeBodyVelPitch = 0.0f;
            def.fakeBodyVelRoll = 0.0f;
            def.fakeBodySideVelPitch = 0.0f;
            def.fakeBodyPitchStrength = 30.0f;
            def.fakeBodyRollStrength = 30.0f;
            def.fakeBodyPitchDampening = 3.0f;
            def.fakeBodyRollDampening = 3.0f;
            def.fakeBodyBoatRockingAmplitude = 5.0f;
            def.fakeBodyBoatRockingPeriod = 3.0f;
            def.fakeBodyBoatRockingRotationPeriod = 240.0f;
            def.fakeBodyBoatRockingFadeoutSpeed = 264.0f;
            def.boatBouncingMinForce = 651.2f;
            def.boatBouncingMaxForce = 651.2f;
            def.boatBouncingRate = 1.5f;
            def.boatBouncingFadeinSpeed = 704.0f;
            def.boatBouncingFadeoutSteeringAngle = 12.0f;
            def.killcamOffset[0] = 50.0f;
            def.killcamOffset[1] = 1000.0f;
            def.killcamOffset[2] = 0.0f;
            def.playerProtected = 1;

            auto& physics = def.vehPhysDef;
            physics.physicsEnabled = 0;
            physics.physPresetName = "";
            physics.physPreset = nullptr;
            physics.accelGraphName = "";
            physics.reverseSpeed = 352.0f;
            physics.maxVelocity = 1760.0f;
            physics.maxPitch = 60.0f;
            physics.maxRoll = 60.0f;
            physics.suspensionTravelFront = 0.0f;
            physics.suspensionTravelRear = 0.0f;
            physics.suspensionStrengthFront = 40.0f;
            physics.suspensionDampingFront = 2.0f;
            physics.suspensionStrengthRear = 40.0f;
            physics.suspensionDampingRear = 2.0f;
            physics.frictionBraking = 5.0f;
            physics.frictionCoasting = 1.0f;
            physics.frictionTopSpeed = 1.0f;
            physics.frictionSide = 2.0f;
            physics.frictionSideRear = 2.0f;
            physics.velocityDependentSlip = 1e-04f;
            physics.rollStability = 0.8f;
            physics.rollResistance = 6160.0f;
            physics.pitchResistance = 316.80002f;
            physics.yawResistance = 6160.0f;
            physics.uprightStrengthPitch = 176.0f;
            physics.uprightStrengthRoll = 616.0f;
            physics.targetAirPitch = 0.0f;
            physics.airYawTorque = 24.64f;
            physics.airPitchTorque = 6.16f;
            physics.minimumMomentumForCollision = 5280.0f;
            physics.collisionLaunchForceScale = 1.75f;
            physics.wreckedMassScale = 0.1f;
            physics.wreckedBodyFriction = 0.6f;
            physics.minimumJoltForNotify = 35200.0f;
            physics.slipThresholdFront = 800.0f;
            physics.slipThresholdRear = 400.0f;
            physics.slipFricScaleFront = 0.2f;
            physics.slipFricScaleRear = 0.1f;
            physics.slipFricRateFront = 1.0f;
            physics.slipFricRateRear = 1.0f;
            physics.slipYawTorque = 49.28f;

            def.boostDuration = 0.0f;
            def.boostRechargeTime = 0.0f;
            def.boostAcceleration = 0.0f;
            def.steeringLerp = 5.0f;
            def.minSteeringScale = 1.0f;
            def.minSteeringSpeed = 0.0f;
            def.camLookEnabled = 0;
            def.camLerp = 8.0f;
            def.camPitchInfluence = 1.0f;
            def.camRollInfluence = 0.6f;
            def.camFovIncrease = 20.0f;
            def.camFovOffset = 4.0f;
            def.camFovSpeed = 65.0f;
            def.trophyEnabled = 0;
            def.trophyRadius = 300.0f;
            def.trophyInactiveRadius = 300.0f;
            def.trophyAmmoCount = 5;
            def.trophyReloadTime = 2.0f;
            std::ranges::fill(def.trophyTags, static_cast<uint16_t>(0u));
            def.compassFriendlyIcon = nullptr;
            def.compassEnemyIcon = nullptr;
            def.compassIconWidth = 40;
            def.compassIconHeight = 40;
            def.engineStartUpLength = 0;
            def.engineRampUpLength = 0;
            def.engineRampDownLength = 0;
            def.suspensionSoftCompression = 0.3f;
            def.suspensionHardCompression = 0.8f;
            def.collisionBlendSpeed = 352.0f;
            def.speedSndBlendSpeed = 704.0f;
            def.surfaceSndPrefix = "";
            def.surfaceSndBlendSpeed = 176.0f;
            def.slideVolume = 0.6f;
            def.slideBlendSpeed = 352.0f;
            def.inAirPitch = 1.3f;
        }
    } // namespace

    namespace
    {
        std::string SoundFileName(const IW3::SoundFile* file)
        {
            if (!file)
                return {};
            if (file->type == IW3::SAT_LOADED)
                return file->u.loadSnd && file->u.loadSnd->name ? file->u.loadSnd->name : "";
            if (file->type == IW3::SAT_STREAMED)
                return std::format("{}/{}", file->u.streamSnd.dir ? file->u.streamSnd.dir : "", file->u.streamSnd.name ? file->u.streamSnd.name : "");
            return {};
        }

        std::string CurveName(const IW3::SndCurve* curve)
        {
            return curve && curve->filename ? curve->filename : "";
        }

        std::optional<std::string> BlendEntryRefusal(const IW3::snd_alias_t& low, const IW3::snd_alias_t& high)
        {
            if (&low == &high)
                return std::nullopt;
            if ((low.soundFile ? low.soundFile->type : 0) != (high.soundFile ? high.soundFile->type : 0) || SoundFileName(low.soundFile) != SoundFileName(high.soundFile))
                return "they don't use the same sound file";
            if (CurveName(low.volumeFalloffCurve) != CurveName(high.volumeFalloffCurve))
                return "they don't have the same volume falloff curve";
            const auto flags = low.flags ^ high.flags;
            if (flags & 0x1)
                return "they don't have the same looping status";
            if (flags & 0xC0)
                return "they are not both loaded or both streamed";
            if (flags & 0x3F00)
                return "they don't use the same channel";
            if (flags & 0x2)
                return "only one of them is a master alias";
            if (flags & 0x4)
                return "only one of them is a slave alias";
            if (flags & 0x8)
                return "they don't use the same fulldrylevel setting";
            if (flags & 0x10)
                return "they don't use the same nowetlevel setting";
            if (low.slavePercentage != high.slavePercentage)
                return "they don't have the same slave percentage";
            if (low.startDelay != high.startDelay)
                return "they don't have the same start delay";
            if ((low.flags & 0x1) && (low.pitchMin != low.pitchMax || high.pitchMin != high.pitchMax))
                return "they loop and at least one of them has a random pitch";
            if ((low.flags & 0x1) && (low.volMin != low.volMax || high.volMin != high.volMax))
                return "they loop and at least one of them has a random volume";
            if (low.secondaryAliasName || high.secondaryAliasName)
                return "one or both has a secondary alias";
            return std::nullopt;
        }
    } // namespace

    std::optional<std::string> Iw3SoundBlendRefusal(const IW3::snd_alias_list_t& low, const IW3::snd_alias_list_t& high)
    {
        for (auto i = 0; i < low.count; i++)
        {
            for (auto j = 0; j < high.count; j++)
            {
                if (auto refusal = BlendEntryRefusal(low.head[i], high.head[j]))
                    return std::format(R"(the engine blends "{}" with "{}" (IW3 0x5BD900, which IW4 shares), but entry {} and entry {} can't blend: {})",
                                       low.aliasName ? low.aliasName : "",
                                       high.aliasName ? high.aliasName : "",
                                       i,
                                       j,
                                       *refusal);
            }
        }
        return std::nullopt;
    }

    bool IsIw3VehicleFile(const std::string_view name, const std::string_view contents)
    {
        return name.starts_with(VEHICLE_DIRECTORY) && name.size() > VEHICLE_DIRECTORY.size() && contents.starts_with(VEHICLE_HEADER)
               && (contents.size() == VEHICLE_HEADER.size() || contents[VEHICLE_HEADER.size()] == '\\');
    }

    std::string Iw3VehicleType(const std::string_view name)
    {
        return std::string(name.starts_with(VEHICLE_DIRECTORY) ? name.substr(VEHICLE_DIRECTORY.size()) : name);
    }

    std::expected<TranslatedVehicle, std::string> TranslateIw3Vehicle(const std::string_view contents)
    {
        if (!contents.starts_with(VEHICLE_HEADER))
            return std::unexpected(std::format(R"(it doesn't start with "{}", the header IW3's parser requires (0x4DEC70))", VEHICLE_HEADER));

        std::vector<std::string_view> tokens;
        auto rest = contents.substr(VEHICLE_HEADER.size());
        while (!rest.empty())
        {
            if (rest.front() != '\\')
                return std::unexpected("its key and value pairs are not separated by backslashes");
            rest.remove_prefix(1u);
            const auto end = rest.find('\\');
            tokens.emplace_back(rest.substr(0u, end));
            rest = end == std::string_view::npos ? std::string_view() : rest.substr(end);
        }
        if (tokens.size() % 2u != 0u)
            return std::unexpected(std::format(R"(its key "{}" has no value)", tokens.back()));

        std::map<std::string_view, Iw3Value> values;
        for (auto index = 0uz; index < tokens.size(); index += 2u)
        {
            const auto key = std::ranges::find(IW3_VEHICLE_KEYS, tokens[index], &Iw3Key::m_name);
            if (key == IW3_VEHICLE_KEYS.end())
                return std::unexpected(std::format(R"(its key "{}" is none of the 33 IW3's vehicle parser reads (0x71CF18))", tokens[index]));
            if (values.contains(key->m_name))
                return std::unexpected(std::format(R"(it sets its key "{}" twice)", key->m_name));
            Iw3Value value;
            if (auto error = ParseValue(*key, tokens[index + 1u], value))
                return std::unexpected(std::move(*error));
            values.emplace(key->m_name, std::move(value));
        }

        const auto value = [&values](const std::string_view key) -> const Iw3Value&
        {
            static const Iw3Value zero;
            const auto found = values.find(key);
            return found == values.end() ? zero : found->second;
        };

        const auto type = value("type").m_int;
        switch (type)
        {
        case IW4::VEH_WHEELS_4:
        case IW4::VEH_TANK:
        case IW4::VEH_HELICOPTER:
            break;
        default:
            return std::unexpected(std::format(R"(its type "{}" has no established IW4 counterpart; only "4 wheel", "tank" and "helicopter" convert)",
                                               IW3_VEHICLE_TYPES[static_cast<std::size_t>(type)]));
        }
        if (value("texureScroll").m_int == 0)
            return std::unexpected("it turns texture scrolling off with texureScroll 0, which IW4 has no field for; IW4 scrolls by textureScrollScale alone");
        if (value("quadBarrel").m_int != 0)
            return std::unexpected("it sets quadBarrel, whose IW4 runtime meaning is not established");

        TranslatedVehicle vehicle{};
        auto& def = vehicle.m_def;
        ApplyUnauthoredProfile(def);

        def.type = static_cast<IW4::VehicleType>(type);
        def.health = IW3_VEHICLE_HEALTH;
        def.quadBarrel = 0;
        def.texScrollScale = value("texureScrollScale").m_float;
        def.topSpeed = value("maxSpeed").m_float;
        def.vehPhysDef.topSpeed = def.topSpeed;
        def.accel = value("accel").m_float;
        def.rotRate = value("rotRate").m_float;
        def.rotAccel = value("rotAccel").m_float;
        def.maxBodyPitch = value("maxBodyPitch").m_float;
        def.maxBodyRoll = value("maxBodyRoll").m_float;
        def.collisionDamage = value("collisionDamage").m_float;
        def.collisionSpeed = value("collisionSpeed").m_float;
        def.bulletDamage = value("bulletDamage").m_int;
        def.armorPiercingDamage = value("armorPiercingDamage").m_int;
        def.grenadeDamage = value("grenadeDamage").m_int;
        def.projectileDamage = value("projectileDamage").m_int;
        def.projectileSplashDamage = value("projectileSplashDamage").m_int;
        def.heavyExplosiveDamage = value("heavyExplosiveDamage").m_int;
        def.suspensionTravel = value("suspensionTravel").m_float;
        def.maxSteeringAngle = value("steerWheels").m_int != 0 ? IW3_STEERING_WHEEL_LIMIT : 0.0f;
        def.turretHorizSpanLeft = value("turretHorizSpanLeft").m_float;
        def.turretHorizSpanRight = value("turretHorizSpanRight").m_float;
        def.turretVertSpanUp = value("turretVertSpanUp").m_float;
        def.turretVertSpanDown = value("turretVertSpanDown").m_float;
        def.turretRotRate = value("turretRotRate").m_float;
        def.engineSndSpeed = value("engineSndSpeed").m_float;

        const auto axle = type == IW4::VEH_TANK ? std::array{IW4::VEH_AXLE_ALL, IW4::VEH_AXLE_ALL, IW4::VEH_AXLE_ALL}
                                                : std::array{IW4::VEH_AXLE_FRONT, IW4::VEH_AXLE_REAR, IW4::VEH_AXLE_REAR};
        def.vehPhysDef.steeringAxle = axle[0];
        def.vehPhysDef.powerAxle = axle[1];
        def.vehPhysDef.brakingAxle = axle[2];

        vehicle.m_turret_weapon = value("turretWeapon").m_string;
        constexpr std::array<std::string_view, IW3_VEHICLE_SOUND_COUNT> soundKeys{
            "lowIdleSnd", "highIdleSnd", "lowEngineSnd", "highEngineSnd", "turretSpinSnd", "turretStopSnd"};
        for (auto index = 0uz; index < soundKeys.size(); index++)
            vehicle.m_sounds[index] = value(soundKeys[index]).m_string;
        return vehicle;
    }
} // namespace porting::iw3_iw4
