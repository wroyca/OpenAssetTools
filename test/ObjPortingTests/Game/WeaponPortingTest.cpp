#include "Game/IW3/IW3.h"
#include "Game/IW3IW4/DroppedClip.h"
#include "Game/IW3IW4/Material/Iw4xTechniques.h"
#include "Game/IW3IW4/NotetrackSoundCorrection.h"
#include "Game/IW3IW4/WeaponCompatibility.h"
#include "Game/IW3IW4/WeaponDependencies.h"
#include "Game/IW3IW4/WeaponFieldTransfer.h"
#include "Game/IW3IW4/WeaponTransfer.h"
#include "Game/IW4/IW4.h"
#include "OatTestPaths.h"
#include "Porting/AssetPorter.h"
#include "PortingTestUtils.h"
#include "StockPortingUtils.h"
#include "StockTestUtils.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <string>
#include <vector>

using namespace porting_test;
using namespace stock_test;
using namespace porting::iw3_iw4;

namespace
{
    using Names = std::map<std::pair<asset_type_t, std::string>, std::string>;

    std::optional<WeaponCompatibility> LoadedCompatibility(const Zone& zone, const std::string& weaponName)
    {
        const auto* record = zone.m_pools.GetAsset<IW4::AssetRawFile>(WeaponCompatibilityRecordName(weaponName));
        if (!record || record->Asset()->compressedLen > 0 || !record->Asset()->data.buffer)
            return std::nullopt;
        const auto compatibility = ReadWeaponCompatibility(std::string_view(record->Asset()->data.buffer, record->Asset()->len));
        if (!compatibility)
            return std::nullopt;
        return *compatibility;
    }

    struct Iw4Stock
    {
        std::vector<std::unique_ptr<Zone>> m_zones;
        std::unique_ptr<Zone> m_iw4x;

        [[nodiscard]] porting::DestinationStock Stock(const bool iw4x) const
        {
            std::vector<const Zone*> zones;
            for (const auto& zone : m_zones)
                zones.emplace_back(zone.get());
            if (!iw4x)
                return porting::DestinationStock(zones);
            zones.emplace_back(m_iw4x.get());
            return porting::DestinationStock(zones).WithCapabilities(Iw4xRuntimeCapabilities());
        }
    };

    Iw4Stock LoadIw4Stock(const fs::path& zoneDirectory)
    {
        Iw4Stock stock;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            stock.m_zones.emplace_back(LoadStockZone(zoneDirectory, name));
        auto iw4x = CreateIw4xStockZone(stock.Stock(false));
        if (!iw4x)
            FAIL(iw4x.error());
        stock.m_iw4x = std::move(*iw4x);
        return stock;
    }

    struct Iw3Source
    {
        std::unique_ptr<SearchPaths> m_resources;
        std::vector<std::unique_ptr<Zone>> m_dependencies;
        std::unique_ptr<Zone> m_zone;
        std::unique_ptr<porting::SourceScope> m_scope;
    };

    Iw3Source LoadIw3Source(const fs::path& root)
    {
        Iw3Source source;
        const auto zones = root / "zone" / "english";
        source.m_resources = LoadResources(root / "main");
        std::vector<const Zone*> dependencies;
        for (const auto& name : DependencyZones("common_mp"))
            dependencies.emplace_back(source.m_dependencies.emplace_back(LoadStockZone(zones, name)).get());
        source.m_zone = LoadStockZone(zones, "common_mp");
        source.m_scope = std::make_unique<porting::SourceScope>(*source.m_zone, dependencies, source.m_resources.get());
        return source;
    }

    template<typename Def_t> Names DestinationNames(const porting::AssetPorter& porter, const Def_t& weapon)
    {
        Names names;
        for (const auto& dependency : WeaponDependencies(weapon))
        {
            const auto name = porter.DestinationNameOf(dependency.m_type, dependency.m_name);
            names[{dependency.m_type, dependency.m_name}] = name.value_or(dependency.m_name);
        }
        return names;
    }

    std::string_view NameOf(const char* name)
    {
        const std::string_view text(name ? name : "");
        return text.starts_with(',') ? text.substr(1) : text;
    }

    std::string Mapped(const Names& names, const asset_type_t type, const char* name)
    {
        const std::string key(NameOf(name));
        const auto found = names.find({type, key});
        return found == names.end() ? key : found->second;
    }

    template<typename Asset_t> bool Holds(const Zone& zone, const std::string& name)
    {
        return zone.m_pools.GetAssetOrAssetReference(Asset_t::EnumEntry, name) != nullptr;
    }

    std::string ScriptStringOf(const Zone& zone, const scr_string_t value)
    {
        if (!value || value >= zone.m_script_strings.Count())
            return {};
        auto isNull = false;
        const auto& text = zone.m_script_strings.Value(value, isNull);
        return isNull ? std::string() : text;
    }

    void AddNotetrackNames(const porting::AssetPorter& porter, const Zone& zone, const IW3::WeaponDef& weapon, Names& names)
    {
        for (const auto value : weapon.notetrackSoundMapValues)
        {
            const auto alias = ScriptStringOf(zone, value);
            const auto intended = porting::iw3_iw4::CorrectedNotetrackSound(alias);
            if (!alias.empty())
                names[{IW3::ASSET_TYPE_SOUND, alias}] = porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, intended).value_or(intended);
        }
    }

    void CheckIw3ToIw4Fields(
        const IW3::WeaponDef& source, const IW4::WeaponCompleteDef& converted, const Names& names, const Zone& zone, const Iw3Source* sourceZones = nullptr)
    {
        const auto* sourceZone = sourceZones ? sourceZones->m_zone.get() : nullptr;
        const auto full = FullWeaponDef(converted);
        for (const auto& field : IW3::weapon_fields)
        {
            INFO(field.szName);
            const auto* destinationField = FindIw4WeaponField(field.szName);
            REQUIRE(destinationField);
            const auto* from = reinterpret_cast<const char*>(&source) + field.iOffset;
            const auto* to = reinterpret_cast<const char*>(full.get()) + destinationField->iOffset;

            if (const auto kind = Iw3WeaponEnumKind(field.iFieldType))
            {
                int expected = 0;
                REQUIRE(TranslateWeaponEnumField(*kind, WeaponGame::IW3, WeaponGame::IW4, from, &expected));
                CHECK(*reinterpret_cast<const int*>(to) == expected);
                continue;
            }

            switch (field.iFieldType)
            {
            case IW3::CSPFT_STRING:
            case IW3::CSPFT_STRING_MAX_STRING_CHARS:
            case IW3::CSPFT_STRING_MAX_QPATH:
            case IW3::CSPFT_STRING_MAX_OSPATH:
                if (std::ranges::find(IW3_PC_UNREAD_RUMBLE_KEYS, std::string_view(field.szName)) != IW3_PC_UNREAD_RUMBLE_KEYS.end())
                    CHECK(NameOf(*reinterpret_cast<const char* const*>(to)).empty());
                else if (std::string_view(field.szName) == "displayName" && !IsEmptyWeaponString(*reinterpret_cast<const char* const*>(from))
                         && NameOf(*reinterpret_cast<const char* const*>(to)) != NameOf(*reinterpret_cast<const char* const*>(from)))
                {
                    const auto key = NameOf(*reinterpret_cast<const char* const*>(to));
                    const auto* entry = zone.m_pools.GetAsset<IW4::AssetLocalize>(std::string(key));
                    REQUIRE(entry);
                    REQUIRE(sourceZones);
                    const std::string sourceKey(NameOf(*reinterpret_cast<const char* const*>(from)));
                    const XAssetInfo<IW3::LocalizeEntry>* sourceEntry = sourceZones->m_zone->m_pools.GetAsset<IW3::AssetLocalize>(sourceKey);
                    for (const auto& dependency : sourceZones->m_dependencies)
                    {
                        if (!sourceEntry)
                            sourceEntry = dependency->m_pools.GetAsset<IW3::AssetLocalize>(sourceKey);
                    }
                    REQUIRE(sourceEntry);
                    CHECK(NameOf(entry->Asset()->value) == NameOf(sourceEntry->Asset()->value));
                }
                else if (IsPoolNameKey(field.szName))
                {
                    if (std::string_view(field.szName) == "sharedAmmoCapName" && IsEmptyWeaponString(*reinterpret_cast<const char* const*>(from)))
                        CHECK(NameOf(*reinterpret_cast<const char* const*>(to)).empty());
                    else
                    {
                        const auto kind = std::string_view(field.szName) == "ammoName" ? "ammo" : std::string_view(field.szName) == "clipName" ? "clip" : "cap";
                        const auto pool = NameOf(*reinterpret_cast<const char* const*>(to));
                        CHECK(pool.starts_with(std::format("porting_iw3_{}_", kind)));
                        CHECK(pool.size() == std::format("porting_iw3_{}_", kind).size() + 32u);
                    }
                }
                else
                    CHECK(NameOf(*reinterpret_cast<const char* const*>(to)) == NameOf(*reinterpret_cast<const char* const*>(from)));
                break;

            case IW3::CSPFT_INT:
            case IW3::CSPFT_MILLISECONDS:
            case IW3::CSPFT_FLOAT:
                CHECK(std::memcmp(from, to, sizeof(int)) == 0);
                break;

            case IW3::CSPFT_QBOOLEAN:
                CHECK(*reinterpret_cast<const bool*>(to) == (*reinterpret_cast<const int*>(from) != 0));
                break;

            case IW3::CSPFT_FX:
            {
                const auto* sourceFx = *reinterpret_cast<const IW3::FxEffectDef* const*>(from);
                const auto* fx = *reinterpret_cast<const IW4::FxEffectDef* const*>(to);
                REQUIRE((sourceFx == nullptr) == (fx == nullptr));
                if (fx)
                    CHECK(NameOf(fx->name) == Mapped(names, IW3::ASSET_TYPE_FX, sourceFx->name));
                break;
            }

            case IW3::CSPFT_XMODEL:
            {
                const auto* sourceModel = *reinterpret_cast<const IW3::XModel* const*>(from);
                const auto* model = *reinterpret_cast<const IW4::XModel* const*>(to);
                REQUIRE((sourceModel == nullptr) == (model == nullptr));
                if (model)
                    CHECK(NameOf(model->name) == Mapped(names, IW3::ASSET_TYPE_XMODEL, sourceModel->name));
                break;
            }

            case IW3::CSPFT_MATERIAL:
            {
                const auto* sourceMaterial = *reinterpret_cast<const IW3::Material* const*>(from);
                const auto* material = *reinterpret_cast<const IW4::Material* const*>(to);
                REQUIRE((sourceMaterial == nullptr) == (material == nullptr));
                if (material)
                    CHECK(NameOf(material->info.name) == Mapped(names, IW3::ASSET_TYPE_MATERIAL, sourceMaterial->info.name));
                break;
            }

            case IW3::CSPFT_SOUND:
            {
                const auto* sourceName = reinterpret_cast<const IW3::SndAliasCustom*>(from)->name;
                const auto* name = reinterpret_cast<const IW4::SndAliasCustom*>(to)->name;
                REQUIRE((sourceName == nullptr) == (name == nullptr));
                if (name)
                {
                    const auto expected = Mapped(names, IW3::ASSET_TYPE_SOUND, sourceName->soundName);
                    CHECK(NameOf(name->soundName) == expected);
                    CHECK(Holds<IW4::AssetSound>(zone, expected));
                }
                break;
            }

            case IW3::WFT_ANIM_NAME:
            {
                const auto* sourceName = *reinterpret_cast<const char* const*>(from);
                const auto* name = *reinterpret_cast<const char* const*>(to);
                if (IsEmptyWeaponString(sourceName))
                    CHECK(IsEmptyWeaponString(name));
                else
                {
                    const auto expected = Mapped(names, IW3::ASSET_TYPE_XANIMPARTS, sourceName);
                    CHECK(NameOf(name) == expected);
                    CHECK(Holds<IW4::AssetXAnim>(zone, expected));
                }
                break;
            }

            case IW3::WFT_BOUNCE_SOUND:
            {
                const auto* sourceSounds = *reinterpret_cast<IW3::SndAliasCustom* const*>(from);
                const auto* sounds = *reinterpret_cast<IW4::SndAliasCustom* const*>(to);
                REQUIRE((sourceSounds == nullptr) == (sounds == nullptr));
                if (!sounds)
                    break;
                for (auto surface = 0; surface < IW4::SURF_TYPE_NUM; surface++)
                {
                    INFO(surface);
                    const auto sourceSurface = surface < IW3::SURF_TYPE_NUM ? surface : 0;
                    const auto* sourceName = sourceSounds[sourceSurface].name;
                    REQUIRE((sourceName == nullptr) == (sounds[surface].name == nullptr));
                    if (sourceName)
                        CHECK(NameOf(sounds[surface].name->soundName) == Mapped(names, IW3::ASSET_TYPE_SOUND, sourceName->soundName));
                }
                break;
            }

            case IW3::WFT_HIDETAGS:
                REQUIRE(sourceZone);
                for (auto index = 0uz; index < std::extent_v<decltype(source.hideTags)>; index++)
                {
                    INFO("tag " << index);
                    CHECK(ScriptStringOf(zone, full->hideTags[index]) == ScriptStringOf(*sourceZone, source.hideTags[index]));
                }
                for (auto index = std::extent_v<decltype(source.hideTags)>; index < std::extent_v<decltype(full->hideTags)>; index++)
                    CHECK(full->hideTags[index] == 0);
                break;

            case IW3::WFT_NOTETRACKSOUNDMAP:
                REQUIRE(sourceZone);
                for (auto index = 0uz; index < std::extent_v<decltype(source.notetrackSoundMapKeys)>; index++)
                {
                    INFO("note " << index);
                    CHECK(ScriptStringOf(zone, full->notetrackSoundMapKeys[index]) == ScriptStringOf(*sourceZone, source.notetrackSoundMapKeys[index]));
                    const auto sourceAlias = ScriptStringOf(*sourceZone, source.notetrackSoundMapValues[index]);
                    const auto alias = ScriptStringOf(zone, full->notetrackSoundMapValues[index]);
                    if (sourceAlias.empty())
                        CHECK(alias.empty());
                    else
                    {
                        CHECK(alias == Mapped(names, IW3::ASSET_TYPE_SOUND, sourceAlias.c_str()));
                        CHECK(Holds<IW4::AssetSound>(zone, alias));
                    }
                }
                break;

            default:
                CHECK(IsZeroIw3WeaponField(&source, field));
                CHECK(IsZeroIw4WeaponField(*full, *destinationField));
                break;
            }
        }
    }

    float Iw4Float(const IW4::WeaponFullDef& weapon, const char* key)
    {
        return WeaponFieldAt<float>(&weapon, FindIw4WeaponField(key)->iOffset);
    }

    bool Iw4Bool(const IW4::WeaponFullDef& weapon, const char* key)
    {
        return WeaponFieldAt<bool>(&weapon, FindIw4WeaponField(key)->iOffset);
    }

    std::vector<const char*> Iw4OnlyKeys()
    {
        std::vector<const char*> keys;
        for (const auto& field : IW4::weapon_fields)
        {
            if (!FindIw3WeaponField(field.szName))
                keys.emplace_back(field.szName);
        }
        return keys;
    }

    void CheckIw4OnlyFields(const IW4::WeaponCompleteDef& converted, const int percentMin, const int percentMax, const bool tracer = false)
    {
        const auto full = FullWeaponDef(converted);
        CHECK(Iw4Bool(*full, "inheritsPerks"));
        CHECK(Iw4Bool(*full, "noDualWield"));
        CHECK(Iw4Bool(*full, "shareAmmo"));
        CHECK(Iw4Bool(*full, "dpadIconShowsAmmo"));
        CHECK(Iw4Float(*full, "penetrateMultiplier") == 1.0f);
        CHECK(WeaponFieldAt<int>(full.get(), FindIw4WeaponField("stunnedTimeBegin")->iOffset) == 500);
        CHECK(WeaponFieldAt<int>(full.get(), FindIw4WeaponField("stunnedTimeLoop")->iOffset) == 500);
        CHECK(WeaponFieldAt<int>(full.get(), FindIw4WeaponField("stunnedTimeEnd")->iOffset) == 500);
        CHECK(Iw4Float(*full, "parallelRiotShieldBounce") == Iw4Float(*full, "parallelDefaultBounce"));
        CHECK(Iw4Float(*full, "parallelSlushBounce") == Iw4Float(*full, "parallelDefaultBounce"));
        CHECK(Iw4Float(*full, "perpendicularRiotShieldBounce") == Iw4Float(*full, "perpendicularDefaultBounce"));
        CHECK(Iw4Float(*full, "perpendicularSlushBounce") == Iw4Float(*full, "perpendicularDefaultBounce"));
        CHECK(full->weapDef.ammoDropClipPercentMin == percentMin);
        CHECK(full->weapDef.ammoDropClipPercentMax == percentMax);
        CHECK(WeaponFieldAt<int>(full.get(), FindIw4WeaponField("rechamberTimeOneHanded")->iOffset) == full->weapDef.iRechamberTime);
        CHECK((full->weapDef.tracerType != nullptr) == tracer);

        const std::array set{"inheritsPerks",
                             "rechamberTimeOneHanded",
                             "tracerType",
                             "noDualWield",
                             "shareAmmo",
                             "dpadIconShowsAmmo",
                             "penetrateMultiplier",
                             "stunnedTimeBegin",
                             "stunnedTimeLoop",
                             "stunnedTimeEnd",
                             "parallelRiotShieldBounce",
                             "parallelSlushBounce",
                             "perpendicularRiotShieldBounce",
                             "perpendicularSlushBounce",
                             "ammoDropClipPercentMin",
                             "ammoDropClipPercentMax"};
        for (const auto* key : Iw4OnlyKeys())
        {
            if (std::ranges::find_if(set,
                                     [key](const char* other)
                                     {
                                         return std::string_view(key) == other;
                                     })
                != set.end())
                continue;
            INFO(key);
            CHECK(IsZeroIw4WeaponField(*full, *FindIw4WeaponField(key)));
        }
    }

    std::vector<std::string> PoolNames(const IW4::WeaponDef& def)
    {
        std::vector<std::string> names;
        for (const auto* name : {def.szAmmoName, def.szClipName, def.szSharedAmmoCapName})
        {
            if (!IsEmptyWeaponString(name))
                names.emplace_back(NameOf(name));
        }
        return names;
    }
} // namespace

namespace
{
    TEST_CASE("IW4 clip percentages reproduce the IW3 dropped clip exactly where the search finds them", "[porting][weapon]")
    {
        const std::vector<std::array<int, 3>> stock{
            {0,   0,   0  },
            {1,   0,   0  },
            {1,   1,   1  },
            {1,   1,   2  },
            {1,   1,   3  },
            {1,   1,   5  },
            {1,   4,   4  },
            {1,   50,  50 },
            {2,   0,   0  },
            {2,   1,   1  },
            {4,   1,   1  },
            {4,   1,   4  },
            {4,   10,  20 },
            {5,   1,   5  },
            {7,   1,   7  },
            {7,   7,   14 },
            {7,   7,   30 },
            {7,   10,  30 },
            {7,   28,  35 },
            {8,   1,   8  },
            {10,  0,   0  },
            {10,  1,   1  },
            {10,  1,   10 },
            {10,  25,  45 },
            {10,  50,  75 },
            {12,  1,   12 },
            {12,  72,  72 },
            {15,  1,   15 },
            {15,  15,  30 },
            {20,  1,   20 },
            {20,  120, 160},
            {20,  160, 220},
            {30,  1,   1  },
            {30,  1,   2  },
            {30,  1,   30 },
            {30,  90,  120},
            {30,  120, 180},
            {30,  150, 180},
            {30,  150, 210},
            {32,  1,   32 },
            {32,  160, 192},
            {50,  1,   50 },
            {50,  90,  120},
            {100, 1,   50 },
            {100, 200, 250},
            {100, 225, 275},
            {150, 1,   300},
        };
        const std::map<std::array<int, 3>, std::pair<int, int>> exact{
            {{2, 1, 1},       {24, 26}},
            {{4, 1, 1},       {12, 16}},
            {{10, 1, 1},      {4, 14} },
            {{30, 1, 1},      {1, 31} },
            {{100, 1, 50},    {0, 100}},
            {{100, 200, 250}, {0, 100}},
            {{100, 225, 275}, {0, 100}},
        };

        for (const auto& [clip, low, high] : stock)
        {
            INFO(std::format("clip {}, {} to {} rounds", clip, low, high));
            const DroppedStock dropped{clip, low, high};
            const auto percentages = FindIw4DroppedClipPercentages(dropped);
            const auto expected = exact.find({clip, low, high});
            if (expected != exact.end())
            {
                REQUIRE(percentages);
                CHECK(*percentages == expected->second);
            }
            else if (clip <= 1 || high <= 0)
            {
                REQUIRE(percentages);
                CHECK(*percentages == std::make_pair(IW4_DROP_CLIP_PERCENT_MIN_DEFAULT, IW4_DROP_CLIP_PERCENT_MAX_DEFAULT));
            }
            else
                CHECK(!percentages);

            if (percentages)
                CHECK(Iw4DroppedClipMatchesIw3(dropped, percentages->first, percentages->second));
        }
    }

    TEST_CASE("The IW3 dropped clip distribution of every affected stock clip size needs the IW4x rule", "[porting][weapon]")
    {
        for (const auto clip : {2, 4, 5, 7, 8, 10, 12, 15, 20, 30, 32, 50, 150})
        {
            INFO(clip);
            const DroppedStock dropped{clip, 1, clip};
            CHECK(!FindIw4DroppedClipPercentages(dropped));

            const auto iw3 = Iw3DroppedClipDistribution(dropped);
            CHECK(iw3.m_draws);
            std::map<int, std::uint32_t> iw4x;
            for (auto random = 0; random < RANDOM_VALUES; random++)
                iw4x[CapDroppedClip(Iw3DroppedClip(clip, random), clip)]++;
            CHECK(iw4x == iw3.m_counts);
            CHECK(iw3.m_counts.size() == static_cast<std::size_t>(clip + 1));
        }

        const auto one = Iw3DroppedClipDistribution({1, 1, 30});
        CHECK(!one.m_draws);
        CHECK(one.m_counts
              == std::map<int, std::uint32_t>{
                  {1, RANDOM_VALUES}
        });
        CHECK(FindIw4DroppedClipPercentages({100, 1, 100}) == std::make_pair(0, 100));
    }

    TEST_CASE("Every dropped clip of the converted IW3 bullet weapons has exact IW4 percentages or the IW4x rule", "[porting][weapon]")
    {
        const std::array<DroppedStock, 11> stocks{
            DroppedStock{100, 1, 50 },
            DroppedStock{12,  1, 12 },
            DroppedStock{150, 1, 300},
            DroppedStock{15,  1, 15 },
            DroppedStock{20,  1, 20 },
            DroppedStock{30,  1, 1  },
            DroppedStock{30,  1, 2  },
            DroppedStock{30,  1, 30 },
            DroppedStock{32,  1, 32 },
            DroppedStock{50,  1, 50 },
            DroppedStock{7,   1, 7  },
        };
        for (const auto& stock : stocks)
        {
            INFO(stock.m_clip_size << " " << stock.m_minimum << ".." << stock.m_maximum);
            const auto iw3 = Iw3DroppedClipDistribution(stock);
            if (const auto percentages = FindIw4DroppedClipPercentages(stock))
            {
                const auto iw4 = Iw4DroppedClipDistribution(stock, percentages->first, percentages->second);
                CHECK(iw4.m_counts == iw3.m_counts);
                continue;
            }
            std::map<int, std::uint32_t> iw4x;
            for (auto random = 0; random < RANDOM_VALUES; random++)
                iw4x[CapDroppedClip(Iw3DroppedClip(stock.m_clip_size, random), stock.High())]++;
            CHECK(iw4x == iw3.m_counts);
        }
        CHECK(FindIw4DroppedClipPercentages({30, 1, 1}));
        CHECK(!FindIw4DroppedClipPercentages({30, 1, 2}));
        CHECK(FindIw4DroppedClipPercentages({100, 1, 50}));
        CHECK(!FindIw4DroppedClipPercentages({150, 1, 300}));
    }

    TEST_CASE("The IW4 dropped clip distribution matches a direct enumeration of the random values", "[porting][weapon]")
    {
        const std::vector<std::array<int, 5>> cases{
            {30,  1, 30,  30,  100},
            {4,   1, 1,   12,  16 },
            {7,   1, 7,   0,   100},
            {10,  1, 10,  50,  50 },
            {100, 1, 100, 0,   100},
            {12,  1, 12,  -40, 300},
            {1,   1, 1,   30,  100}
        };
        for (const auto& [clip, low, high, percentMin, percentMax] : cases)
        {
            INFO(std::format("clip {}, {} to {} rounds, {}% to {}%", clip, low, high, percentMin, percentMax));
            const DroppedStock dropped{clip, low, high};
            std::map<int, std::uint32_t> direct;
            for (auto random = 0; random < RANDOM_VALUES; random++)
            {
                auto amount = 1;
                if (clip != 1)
                {
                    const auto percent = percentMax <= percentMin ? percentMax : percentMin + random % (percentMax - percentMin + 1);
                    amount = static_cast<int>(static_cast<float>(clip) * (static_cast<float>(percent) / 100.0f) + 0.5f);
                }
                direct[std::min(amount, high)] += clip != 1 && percentMax > percentMin ? 1u : (random == 0 ? RANDOM_VALUES : 0u);
            }
            std::erase_if(direct,
                          [](const auto& entry)
                          {
                              return entry.second == 0;
                          });
            const auto distribution = Iw4DroppedClipDistribution(dropped, percentMin, percentMax);
            CHECK(distribution.m_counts == direct);
            CHECK(distribution.m_draws == (clip != 1 && percentMax > percentMin));
        }
    }

    TEST_CASE("No stock IW4 zone holds an IW4x weapon compatibility record", "[porting][iw4][weapon][stockzones]")
    {
        const auto* root = std::getenv("OAT_IW4_PATH");
        if (!root)
            SKIP("OAT_IW4_PATH must be set");

        auto zones = 0;
        for (const auto& entry : fs::directory_iterator(fs::path(root) / "zone" / "english"))
        {
            if (entry.path().extension() != ".ff")
                continue;
            const auto zone = LoadStockZone(entry.path().parent_path(), entry.path().stem().string());
            if (!zone)
                continue;
            zones++;
            for (const auto* rawFile : zone->m_pools.PoolAssets<IW4::AssetRawFile>())
            {
                INFO(entry.path().stem().string() << " " << rawFile->m_name);
                CHECK(!std::string_view(rawFile->m_name).starts_with(IW4X_WEAPON_COMPATIBILITY_PREFIX));
            }
        }
        CHECK(zones > 0);
    }

    TEST_CASE("IW4x weapon compatibility records keep their capabilities and refuse what the format doesn't define", "[porting][weapon]")
    {
        const WeaponCompatibility both{
            true, Iw3Tracer{IW3_TRACER_CHANCE, IW3_FIRST_PERSON_TRACER_CHANCE}
        };
        const auto text = WriteWeaponCompatibility(both);
        CHECK(text == "iw4x weapon compatibility 2\ngameplay iw3_dropped_clip\nrenderer iw3_tracer 0.2 0.5\n");
        CHECK(ReadWeaponCompatibility(text) == both);
        CHECK(ReadWeaponCompatibility("iw4x weapon compatibility 2\n") == WeaponCompatibility{});
        CHECK(ReadWeaponCompatibility("iw4x weapon compatibility 2\nrenderer iw3_tracer 0 1\n")
              == WeaponCompatibility{
                  false, Iw3Tracer{0.0f, 1.0f}
        });
        CHECK(ReadWeaponCompatibility("iw4x weapon compatibility 2\nrenderer iw3_tracer 1 0\n")
              == WeaponCompatibility{
                  false, Iw3Tracer{1.0f, 0.0f}
        });

        for (const auto* invalid : {"",
                                    "iw4x weapon compatibility 1\n",
                                    "iw4x weapon compatibility 1\niw3_dropped_clip\n",
                                    "iw4x weapon compatibility 3\n",
                                    "iw4x weapon compatibility 2\niw3_dropped_clip\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_dropped_clip\n",
                                    "iw4x weapon compatibility 2\ngameplay iw3_tracer 0.2 0.5\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_skin\n",
                                    "iw4x weapon compatibility 2\ngameplay iw3_skin\n",
                                    "iw4x weapon compatibility 2\naudio iw3_tracer 0.2 0.5\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_tracer 1.01 0.5\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_tracer -0.01 0.5\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_tracer nan 0.5\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_tracer 0.2\n",
                                    "iw4x weapon compatibility 2\nrenderer iw3_tracer 0.2 0.5x\n",
                                    "iw4x weapon compatibility 2\ngameplay iw3_dropped_clip\ngameplay iw3_dropped_clip\n"})
        {
            INFO(invalid);
            CHECK(!ReadWeaponCompatibility(invalid));
        }
        CHECK(WeaponCompatibilityRecordName("mp5_mp") == "iw4x/compatibility/iw3/weapon/mp5_mp");
    }

    TEST_CASE("The IW3 M21 ACOG's misspelled notetrack sound converts to the alias it was meant to name", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto destinationStock = stock.Stock(true);

        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        std::string intended;
        {
            auto source = LoadIw3Source(iw3Root);
            const auto* weapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("m21_acog_mp");
            REQUIRE(weapon);
            CHECK(std::ranges::any_of(weapon->Asset()->notetrackSoundMapValues,
                                      [&source](const scr_string_t value)
                                      {
                                          return ScriptStringOf(*source.m_zone, value) == "weap_m14sniper_chamber_close_plrv";
                                      }));

            porting::AssetPorter porter(*source.m_scope, destination.m_context, destinationStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"m21_acog_mp"});
            if (!ported)
                FAIL(ported.error());
            REQUIRE(!ported->empty());
            privateName = (*ported)[0].second;
            const auto name = porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, "weap_m14sniper_chamber_close_plr");
            REQUIRE(name);
            intended = *name;
            CHECK(!porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, "weap_m14sniper_chamber_close_plrv"));
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
        REQUIRE(weapon);
        const auto full = FullWeaponDef(*weapon->Asset());
        auto found = false;
        for (auto index = 0uz; index < std::extent_v<decltype(full->notetrackSoundMapKeys)>; index++)
        {
            if (ScriptStringOf(*loaded, full->notetrackSoundMapKeys[index]) != "weap_m14sniper_chamber_close_plr")
                continue;
            found = true;
            CHECK(ScriptStringOf(*loaded, full->notetrackSoundMapValues[index]) == intended);
        }
        CHECK(found);
        CHECK(Holds<IW4::AssetSound>(*loaded, intended));
    }

    TEST_CASE("The IW3 frag grenade converts privately to IW4x after the source zones are gone", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw4Zones = fs::path(iw4Root) / "zone" / "english";
        const auto stock = LoadIw4Stock(iw4Zones);
        const auto destinationStock = stock.Stock(true);

        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        Names names;
        std::vector<porting::RuntimeRequirement> requirements;
        {
            auto source = LoadIw3Source(iw3Root);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, destinationStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"frag_grenade_mp"});
            if (!ported)
                FAIL(ported.error());
            REQUIRE(!ported->empty());
            CHECK((*ported)[0].first == "frag_grenade_mp");
            privateName = (*ported)[0].second;
            CHECK(privateName != "frag_grenade_mp");
            const auto* weapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("frag_grenade_mp");
            REQUIRE(weapon);
            names = DestinationNames(porter, *weapon->Asset());
            AddNotetrackNames(porter, *source.m_zone, *weapon->Asset(), names);
            requirements = porter.RuntimeRequirements();
            porter.Complete();
        }

        CHECK(!requirements.empty());
        CHECK(std::ranges::all_of(requirements,
                                  [](const porting::RuntimeRequirement& requirement)
                                  {
                                      return requirement.m_capability == porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE
                                             && requirement.m_asset_type == IW4::ASSET_TYPE_MATERIAL;
                                  }));
        CHECK(std::ranges::any_of(requirements,
                                  [](const porting::RuntimeRequirement& requirement)
                                  {
                                      return requirement.m_asset_name == "mc/mtl_marine_glove";
                                  }));

        const auto loaded = WriteAndLoad(destination);
        const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
        REQUIRE(weapon);
        CHECK(!loaded->m_pools.GetAssetOrAssetReference(IW4::ASSET_TYPE_WEAPON, "frag_grenade_mp"));
        auto weapons = 0;
        for ([[maybe_unused]] const auto* any : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            weapons++;
        CHECK(weapons == 1);

        const auto& converted = *weapon->Asset();
        CHECK(NameOf(converted.szInternalName) == privateName);
        REQUIRE(converted.weapDef);

        const auto source = LoadIw3Source(iw3Root);
        const auto* sourceWeapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("frag_grenade_mp");
        REQUIRE(sourceWeapon);
        CheckIw3ToIw4Fields(*sourceWeapon->Asset(), converted, names, *loaded, &source);
        CheckIw4OnlyFields(converted, 12, 16);

        const auto* hands = converted.weapDef->handXModel;
        REQUIRE(hands);
        CHECK(NameOf(hands->name) == Mapped(names, IW3::ASSET_TYPE_XMODEL, "viewmodel_base_viewhands"));

        const auto* stockFrag = stock.m_zones[1]->m_pools.GetAsset<IW4::AssetWeapon>("frag_grenade_mp");
        REQUIRE(stockFrag);
        const auto& stockDef = *stockFrag->Asset()->weapDef;
        const auto& def = *converted.weapDef;
        CHECK(def.iAmmoIndex == stockDef.iAmmoIndex);
        CHECK(def.iClipIndex == stockDef.iClipIndex);
        CHECK(def.iSharedAmmoCapIndex == stockDef.iSharedAmmoCapIndex);
        CHECK(def.iUseHintStringIndex == stockDef.iUseHintStringIndex);
        CHECK(def.dropHintStringIndex == stockDef.dropHintStringIndex);
        CHECK(converted.altWeaponIndex == stockFrag->Asset()->altWeaponIndex);
        for (auto index = 0; index < IW4::NUM_WEAP_ANIMS; index++)
        {
            INFO("animation " << index);
            CHECK((converted.szXAnims[index] != nullptr) == (stockFrag->Asset()->szXAnims[index] != nullptr));
            CHECK((def.szXAnimsRightHanded[index] != nullptr) == (stockDef.szXAnimsRightHanded[index] != nullptr));
            CHECK((def.szXAnimsLeftHanded[index] != nullptr) == (stockDef.szXAnimsLeftHanded[index] != nullptr));
        }
        CHECK(def.fOOPosAnimLength[0] == sourceWeapon->Asset()->fOOPosAnimLength[0]);
        CHECK(def.fOOPosAnimLength[1] == sourceWeapon->Asset()->fOOPosAnimLength[1]);

        const auto pools = PoolNames(def);
        CHECK(!pools.empty());
        for (const auto& zone : stock.m_zones)
        {
            for (const auto* stockWeapon : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                CHECK(stockWeapon->m_name != privateName);
                for (const auto& name : PoolNames(*stockWeapon->Asset()->weapDef))
                    CHECK(std::ranges::find(pools, name) == pools.end());
            }
        }
    }

    TEST_CASE("IW3 bullet weapons convert privately to IW4x after the source zones are gone", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string weaponName = GENERATE("mp5_mp", "mp5_silencer_mp", "p90_acog_mp", "ak47_mp", "m4_reflex_mp", "m60e4_grip_mp", "deserteagle_mp");
        INFO(weaponName);

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        Names names;
        std::vector<porting::RuntimeRequirement> requirements;
        {
            auto source = LoadIw3Source(iw3Root);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(true));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({weaponName});
            if (!ported)
                FAIL(ported.error());
            REQUIRE(!ported->empty());
            CHECK((*ported)[0].first == weaponName);
            privateName = (*ported)[0].second;
            const auto* weapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>(weaponName);
            REQUIRE(weapon);
            names = DestinationNames(porter, *weapon->Asset());
            AddNotetrackNames(porter, *source.m_zone, *weapon->Asset(), names);
            requirements = porter.RuntimeRequirements();
            porter.Complete();
        }

        const auto required = [&](const porting::RuntimeCapability capability)
        {
            return std::ranges::any_of(requirements,
                                       [&](const porting::RuntimeRequirement& requirement)
                                       {
                                           return requirement.m_capability == capability && requirement.m_asset_name == privateName;
                                       });
        };
        CHECK(required(porting::RuntimeCapability::IW4X_IW3_TRACER));

        const auto loaded = WriteAndLoad(destination);
        const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
        REQUIRE(weapon);
        auto weapons = 0;
        for ([[maybe_unused]] const auto* any : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            weapons++;
        CHECK(weapons == 1);

        const auto& converted = *weapon->Asset();
        REQUIRE(converted.weapDef);
        const auto source = LoadIw3Source(iw3Root);
        const auto* sourceWeapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>(weaponName);
        REQUIRE(sourceWeapon);
        const auto& sourceDef = *sourceWeapon->Asset();

        const auto compatibility = LoadedCompatibility(*loaded, privateName);
        REQUIRE(compatibility);
        REQUIRE(compatibility->m_iw3_tracer);
        CHECK(compatibility->m_iw3_tracer->m_chance == IW3_TRACER_CHANCE);
        CHECK(compatibility->m_iw3_tracer->m_first_person_chance == IW3_FIRST_PERSON_TRACER_CHANCE);
        CHECK(compatibility->m_iw3_dropped_clip == required(porting::RuntimeCapability::IW4X_IW3_DROPPED_CLIP));

        if (compatibility->m_iw3_dropped_clip)
            CheckIw4OnlyFields(converted, IW4X_IW3_CLIP_FALLBACK_PERCENT_MIN, IW4X_IW3_CLIP_FALLBACK_PERCENT_MAX, true);
        else
        {
            CHECK(converted.weapDef->ammoDropClipPercentMin <= converted.weapDef->ammoDropClipPercentMax);
            CheckIw4OnlyFields(converted, converted.weapDef->ammoDropClipPercentMin, converted.weapDef->ammoDropClipPercentMax, true);
        }

        CheckIw3ToIw4Fields(sourceDef, converted, names, *loaded, &source);

        const auto* tracer = converted.weapDef->tracerType;
        REQUIRE(tracer);
        CHECK(tracer->speed == IW3_TRACER_SPEED);
        CHECK(tracer->beamLength == IW3_TRACER_LENGTH);
        CHECK(tracer->beamWidth == IW3_TRACER_WIDTH);
        CHECK(tracer->screwDist == IW3_TRACER_SCREW_DIST);
        CHECK(tracer->screwRadius == IW3_TRACER_SCREW_RADIUS);
        CHECK(tracer->drawInterval == 1u);
        for (const auto& color : tracer->colors)
            for (const auto component : color)
                CHECK(component == 1.0f);
        REQUIRE(tracer->material);
        CHECK(Holds<IW4::AssetMaterial>(*loaded, NameOf(tracer->material->info.name).data()));
        CHECK(Holds<IW4::AssetTracer>(*loaded, NameOf(tracer->name).data()));

        for (const auto& zone : stock.m_zones)
        {
            for (const auto* stockWeapon : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
                CHECK(stockWeapon->m_name != privateName);
        }
    }

    TEST_CASE("The IW3 lit shell casing material takes the sort of its stock IW4 counterpart", "[porting][iw3][iw4][weapon][material][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto* stockShell = stock.m_zones[1]->m_pools.GetAsset<IW4::AssetMaterial>("mc/mtl_fx_shell_alpha");
        REQUIRE(stockShell);

        auto source = LoadIw3Source(iw3Root);
        const auto* shell = source.m_zone->m_pools.GetAsset<IW3::AssetMaterial>("mc/mtl_fx_shell_alpha");
        REQUIRE(shell);
        CHECK(shell->Asset()->info.sortKey == 59);

        Destination destination(GameId::IW4, "mod", true);
        std::string modelName;
        {
            porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(false));
            const auto ported = porter.PortPrivate<IW3::AssetXModel>({"fx_rifle_shell_blur"});
            if (!ported)
                FAIL(ported.error());
            CHECK(porter.RuntimeRequirements().empty());
            modelName = (*ported)[0].second;
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* model = loaded->m_pools.GetAsset<IW4::AssetXModel>(modelName);
        REQUIRE(model);
        REQUIRE(model->Asset()->numsurfs == 1);
        const auto* material = model->Asset()->materialHandles[0];
        REQUIRE(material);
        CHECK(NameOf(material->info.name).starts_with("mc/porting_iw3_"));
        const auto& converted = *material;
        const auto& expected = *stockShell->Asset();
        CHECK(converted.info.sortKey == 33);
        CHECK(converted.info.sortKey == expected.info.sortKey);
        CHECK(converted.cameraRegion == expected.cameraRegion);
        REQUIRE(converted.techniqueSet);
        CHECK(NameOf(converted.techniqueSet->name) == NameOf(expected.techniqueSet->name));
    }

    TEST_CASE("Original IW4 refuses IW3 bullet weapons without the IW4x capabilities", "[porting][iw3][iw4][weapon][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(false));
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"mp5_mp"});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("capability") != std::string::npos);
    }

    std::vector<porting::RuntimeCapability> CapabilitiesWithout(const porting::RuntimeCapability excluded)
    {
        std::vector<porting::RuntimeCapability> capabilities;
        for (const auto capability : IW4X_RUNTIME_CAPABILITIES)
        {
            if (capability != excluded)
                capabilities.emplace_back(capability);
        }
        return capabilities;
    }

    struct CapabilityCase
    {
        const char* m_weapon;
        porting::RuntimeCapability m_capability;
        const char* m_refusal;
        bool WeaponCompatibility::* m_record;
    };

    TEST_CASE("IW3 weapons that need an IW4x IW3 capability are refused without it and record it with it after the source zones are gone",
              "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto capabilityCase = GENERATE(
            CapabilityCase{"rpd_acog_mp",
                           porting::RuntimeCapability::IW4X_IW3_HIDE_TAGS,
                           "which IW4 hides with it and IW3 doesn't",
                           &WeaponCompatibility::m_iw3_hide_tags},
            CapabilityCase{"c4_mp", porting::RuntimeCapability::IW4X_IW3_STICKINESS, "records no client", &WeaponCompatibility::m_iw3_stickiness},
            CapabilityCase{
                "winchester1200_mp", porting::RuntimeCapability::IW4X_IW3_ADS_CROSSHAIR, "moves the crosshair", &WeaponCompatibility::m_iw3_ads_crosshair});
        INFO(capabilityCase.m_weapon);

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");

        {
            auto source = LoadIw3Source(iw3Root);
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(source.m_scope->WithEngineDefaults(),
                                        destination.m_context,
                                        stock.Stock(true).WithCapabilities(CapabilitiesWithout(capabilityCase.m_capability)));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({capabilityCase.m_weapon});
            REQUIRE(!ported);
            INFO(ported.error());
            CHECK(ported.error().find(capabilityCase.m_refusal) != std::string::npos);
            CHECK(ported.error().find("capability") != std::string::npos);
        }

        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        {
            auto source = LoadIw3Source(iw3Root);
            porting::AssetPorter porter(source.m_scope->WithEngineDefaults(), destination.m_context, stock.Stock(true));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({capabilityCase.m_weapon});
            if (!ported)
                FAIL(ported.error());
            privateName = (*ported)[0].second;
            CHECK(std::ranges::any_of(porter.RuntimeRequirements(),
                                      [&](const porting::RuntimeRequirement& requirement)
                                      {
                                          return requirement.m_capability == capabilityCase.m_capability && requirement.m_asset_type == IW4::ASSET_TYPE_WEAPON
                                                 && requirement.m_asset_name == privateName;
                                      }));
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        REQUIRE(loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName));
        const auto compatibility = LoadedCompatibility(*loaded, privateName);
        REQUIRE(compatibility);
        CHECK((*compatibility).*capabilityCase.m_record);
    }

    TEST_CASE("Original IW4 refuses the IW3 capabilities that only IW4x provides", "[porting][iw3][iw4][weapon][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const std::string weaponName = GENERATE("rpd_acog_mp", "c4_mp", "winchester1200_mp");
        INFO(weaponName);
        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(false));
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({weaponName});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("capability") != std::string::npos);
    }

    TEST_CASE("The IW3 sentinel weapon none is refused and no definition is made for it", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        REQUIRE(source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("none"));
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(true));
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"none"});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("sentinel for no weapon") != std::string::npos);
    }

    TEST_CASE("An IW3 sound that no IW3 zone holds resolves to the engine's default sound only in a scope with engine defaults",
              "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        auto source = LoadIw3Source(iw3Root);
        const auto withDefaults = source.m_scope->WithEngineDefaults();
        CHECK(!source.m_scope->ResolvesEngineDefaults());
        CHECK(withDefaults.ResolvesEngineDefaults());
        CHECK(!source.m_scope->IsSameScope(withDefaults));

        CHECK(!source.m_scope->Resolve(IW3::ASSET_TYPE_SOUND, "weap_m14sniper_chamber_close_plrv"));
        const auto* resolved = withDefaults.Resolve(IW3::ASSET_TYPE_SOUND, "weap_m14sniper_chamber_close_plrv");
        REQUIRE(resolved);
        CHECK(resolved->m_name == "null");
        CHECK(resolved == source.m_scope->Resolve(IW3::ASSET_TYPE_SOUND, "null"));
        for (const auto* sound : source.m_zone->m_pools.PoolAssets<IW3::AssetSound>())
        {
            INFO(sound->m_name);
            CHECK(withDefaults.Resolve(IW3::ASSET_TYPE_SOUND, sound->m_name) == source.m_scope->Resolve(IW3::ASSET_TYPE_SOUND, sound->m_name));
        }
        CHECK(!withDefaults.Resolve(IW3::ASSET_TYPE_XMODEL, "viewmodel_missing_model"));

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        {
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(true));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"m21_acog_mp"});
            if (!ported)
                FAIL(ported.error());
            CHECK(!porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, "weap_m14sniper_chamber_close_plrv"));
            CHECK(!porter.DestinationNameOf(IW3::ASSET_TYPE_SOUND, "null"));
        }

        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        {
            porting::AssetPorter porter(withDefaults, destination.m_context, stock.Stock(true));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"m21_acog_mp"});
            if (!ported)
                FAIL(ported.error());
            privateName = (*ported)[0].second;
            porter.Complete();
        }
        const auto loaded = WriteAndLoad(destination);
        REQUIRE(loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName));
    }

    TEST_CASE("Several IW3 weapon graphs convert together into one zone with stable private identities after the source zones are gone",
              "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto iw4xStock = stock.Stock(true);

        struct Converted
        {
            std::string m_name;
            std::string m_alt;
            std::string m_ammo;
            std::string m_clip;
        };

        const std::vector<std::string> weapons{
            "mp5_mp", "mp5_silencer_mp", "mp5_acog_mp", "ak47_gl_mp", "gl_ak47_mp", "m16_gl_mp", "gl_m16_mp", "winchester1200_mp", "c4_mp", "rpd_acog_mp"};

        const auto convert = [&](const std::vector<std::string>& roots)
        {
            auto source = LoadIw3Source(iw3Root);
            Destination destination(GameId::IW4, "mod", true);
            std::map<std::string, std::string> privateNames;
            {
                porting::AssetPorter porter(source.m_scope->WithEngineDefaults(), destination.m_context, iw4xStock);
                for (const auto& root : roots)
                {
                    const auto ported = porter.PortPrivate<IW3::AssetWeapon>({root});
                    if (!ported)
                        FAIL(ported.error());
                }
                for (const auto& name : weapons)
                {
                    const auto privateName = porter.DestinationNameOf(IW3::ASSET_TYPE_WEAPON, name);
                    REQUIRE(privateName);
                    privateNames[name] = *privateName;
                }
                porter.Complete();
            }
            source.m_scope.reset();
            source.m_zone.reset();
            source.m_dependencies.clear();

            const auto loaded = WriteAndLoad(destination);
            std::map<std::string, Converted> converted;
            for (const auto& [name, privateName] : privateNames)
            {
                INFO(name);
                const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
                REQUIRE(weapon);
                const auto& complete = *weapon->Asset();
                converted[name] = Converted{
                    privateName,
                    std::string(NameOf(complete.szAltWeaponName)),
                    std::string(NameOf(complete.weapDef->szAmmoName)),
                    std::string(NameOf(complete.weapDef->szClipName)),
                };
            }

            auto count = 0uz;
            for (const auto* weapon : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                if (!weapon->IsReference())
                    count++;
            }
            CHECK(count == weapons.size());
            return converted;
        };

        const auto forward = convert({"mp5_mp", "mp5_silencer_mp", "mp5_acog_mp", "ak47_gl_mp", "m16_gl_mp", "winchester1200_mp", "c4_mp", "rpd_acog_mp"});
        const auto reversed = convert({"rpd_acog_mp", "c4_mp", "winchester1200_mp", "gl_m16_mp", "gl_ak47_mp", "mp5_acog_mp", "mp5_silencer_mp", "mp5_mp"});

        for (const auto& name : weapons)
        {
            INFO(name);
            const auto& first = forward.at(name);
            const auto& second = reversed.at(name);
            CHECK(first.m_name == second.m_name);
            CHECK(first.m_alt == second.m_alt);
            CHECK(first.m_ammo == second.m_ammo);
            CHECK(first.m_clip == second.m_clip);
            const auto inStock = std::ranges::any_of(stock.m_zones,
                                                     [&name](const auto& zone)
                                                     {
                                                         return zone->m_pools.template GetAsset<IW4::AssetWeapon>(name) != nullptr;
                                                     });
            if (inStock)
            {
                CHECK(first.m_name.starts_with("porting_iw3_"));
                CHECK(first.m_name.ends_with("_mp"));
            }
            else
                CHECK(first.m_name == name);
            CHECK(first.m_name.size() <= 63u);
            CHECK(std::format("weapon_{}", first.m_name).size() < 256u);
            CHECK(first.m_ammo.starts_with("porting_iw3_ammo_"));
            CHECK(first.m_ammo.size() <= 63u);
            CHECK(first.m_clip.size() <= 63u);
            for (const auto& zone : stock.m_zones)
            {
                for (const auto* stockWeapon : zone->m_pools.PoolAssets<IW4::AssetWeapon>())
                {
                    CHECK(stockWeapon->m_name != first.m_name);
                    CHECK(NameOf(stockWeapon->Asset()->weapDef->szAmmoName) != first.m_ammo);
                    CHECK(NameOf(stockWeapon->Asset()->weapDef->szClipName) != first.m_clip);
                }
            }
        }

        const auto& mp5 = forward.at("mp5_mp");
        for (const auto* sibling : {"mp5_silencer_mp", "mp5_acog_mp"})
        {
            INFO(sibling);
            const auto& other = forward.at(sibling);
            CHECK(other.m_alt.empty());
            CHECK(other.m_ammo == mp5.m_ammo);
            CHECK(other.m_clip != mp5.m_clip);
        }
        CHECK(mp5.m_alt.empty());

        CHECK(forward.at("ak47_gl_mp").m_alt == forward.at("gl_ak47_mp").m_name);
        CHECK(forward.at("gl_ak47_mp").m_alt == forward.at("ak47_gl_mp").m_name);
        CHECK(forward.at("m16_gl_mp").m_alt == forward.at("gl_m16_mp").m_name);
        CHECK(forward.at("gl_ak47_mp").m_ammo != forward.at("gl_m16_mp").m_ammo);
        CHECK(forward.at("ak47_gl_mp").m_ammo != mp5.m_ammo);
        CHECK(forward.at("ak47_gl_mp").m_ammo != forward.at("m16_gl_mp").m_ammo);

        std::set<std::string> ammo;
        std::set<std::string> clips;
        for (const auto& name : weapons)
        {
            ammo.emplace(forward.at(name).m_ammo);
            clips.emplace(forward.at(name).m_clip);
        }
        CHECK(ammo.size() == 8u);
        CHECK(clips.size() == weapons.size());
    }

    TEST_CASE("An IW3 weapon with a required animation that no source zone has is refused", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        auto* mp5 = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("mp5_mp");
        REQUIRE(mp5);
        REQUIRE(!IsEmptyWeaponString(mp5->Asset()->szXAnims[IW3::WEAP_ANIM_FIRE]));
        mp5->Asset()->szXAnims[IW3::WEAP_ANIM_FIRE] = "viewmodel_mp5_fire_missing";
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(true));
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"mp5_mp"});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("fireAnim") != std::string::npos);
        CHECK(ported.error().find("viewmodel_mp5_fire_missing") != std::string::npos);
    }

    TEST_CASE("An IW3 weapon with an ADS zoom wider than the smallest IW4 field of view is refused", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        CHECK(!CheckAdsZoomFov(65.0f, true));
        CHECK(CheckAdsZoomFov(65.5f, true));
        CHECK(!CheckAdsZoomFov(80.0f, false));

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        auto* mp5 = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("mp5_mp");
        REQUIRE(mp5);
        mp5->Asset()->fAdsZoomFov = 70.0f;
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, stock.Stock(true));
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"mp5_mp"});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("adsZoomFov") != std::string::npos);
    }

    TEST_CASE("Original IW4 refuses the IW3 frag grenade for the skin shading of its hands", "[porting][iw3][iw4][weapon][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto destinationStock = stock.Stock(false);
        auto source = LoadIw3Source(iw3Root);
        Destination destination(GameId::IW4, "mod", true);
        porting::AssetPorter porter(*source.m_scope, destination.m_context, destinationStock);
        const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"frag_grenade_mp"});
        REQUIRE(!ported);
        INFO(ported.error());
        CHECK(ported.error().find("IW4x skin technique set capability") != std::string::npos);
        CHECK(ported.error().find("handModel") != std::string::npos);
    }

    TEST_CASE("An IW3 bullet weapon is refused without the IW4x IW3 tracer", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");

        {
            auto source = LoadIw3Source(iw3Root);
            Destination destination(GameId::IW4, "mod", true);
            const auto withoutTracer =
                stock.Stock(true).WithCapabilities({porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE, porting::RuntimeCapability::IW4X_IW3_DROPPED_CLIP});
            porting::AssetPorter porter(*source.m_scope, destination.m_context, withoutTracer);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"mp5_mp"});
            REQUIRE(!ported);
            CHECK(ported.error().find("fires bullets") != std::string::npos);
            CHECK(ported.error().find("IW4x IW3 tracer capability") != std::string::npos);
        }
    }

    TEST_CASE("An IW3 weapon without exact IW4 clip percentages needs the IW4x dropped clip", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        auto source = LoadIw3Source(iw3Root);
        auto* frag = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("frag_grenade_mp");
        REQUIRE(frag);
        frag->Asset()->iDropAmmoMax = 4;

        {
            const auto withoutDroppedClip = stock.Stock(true).WithCapabilities({porting::RuntimeCapability::IW4X_SKIN_TECHNIQUE});
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, withoutDroppedClip);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"frag_grenade_mp"});
            REQUIRE(!ported);
            CHECK(ported.error().find("no IW4 clip percentages reproduce the IW3 dropped clip of clip size 4 with 1 to 4 dropped rounds") != std::string::npos);
            CHECK(ported.error().find("IW4x IW3 dropped clip capability") != std::string::npos);
        }

        const auto iw4xStock = stock.Stock(true);
        Destination destination(GameId::IW4, "mod", true);
        std::string privateName;
        {
            porting::AssetPorter porter(*source.m_scope, destination.m_context, iw4xStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"frag_grenade_mp"});
            if (!ported)
                FAIL(ported.error());
            privateName = (*ported)[0].second;
            CHECK(std::ranges::any_of(porter.RuntimeRequirements(),
                                      [&privateName](const porting::RuntimeRequirement& requirement)
                                      {
                                          return requirement.m_capability == porting::RuntimeCapability::IW4X_IW3_DROPPED_CLIP
                                                 && requirement.m_asset_type == IW4::ASSET_TYPE_WEAPON && requirement.m_asset_name == privateName;
                                      }));
            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
        REQUIRE(weapon);
        CHECK(weapon->Asset()->weapDef->ammoDropClipPercentMin == IW4X_IW3_CLIP_FALLBACK_PERCENT_MIN);
        CHECK(weapon->Asset()->weapDef->ammoDropClipPercentMax == IW4X_IW3_CLIP_FALLBACK_PERCENT_MAX);
        CHECK(LoadedCompatibility(*loaded, privateName) == WeaponCompatibility{true, std::nullopt});
        CHECK(weapon->Asset()->iClipSize == 4);
        CHECK(weapon->Asset()->ammoDropStockMax == 4);
    }

    TEST_CASE("IW3 reload configurations keep every reload field in IW4 after the source zones are gone", "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto iw4xStock = stock.Stock(true);

        struct Reload
        {
            int m_clip_size;
            int m_reload;
            int m_reload_empty;
            int m_reload_add;
            int m_start;
            int m_start_add_time;
            int m_end;
            int m_ammo_add;
            int m_start_add;
            int m_rechamber_bolt;
            bool m_segmented;
            bool m_bolt_action;
            bool m_no_partial;

            bool operator==(const Reload&) const = default;
        };

        const auto sourceReload = [](const IW3::WeaponDef& weapon)
        {
            return Reload{
                weapon.iClipSize,
                weapon.iReloadTime,
                weapon.iReloadEmptyTime,
                weapon.iReloadAddTime,
                weapon.iReloadStartTime,
                weapon.iReloadStartAddTime,
                weapon.iReloadEndTime,
                weapon.iReloadAmmoAdd,
                weapon.iReloadStartAdd,
                weapon.iRechamberBoltTime,
                weapon.bSegmentedReload != 0,
                weapon.bBoltAction != 0,
                weapon.bNoPartialReload != 0,
            };
        };

        const std::vector<std::string> names{"m40a3_mp", "remington700_mp", "dragunov_mp", "barrett_mp", "winchester1200_mp", "m1014_mp"};
        auto source = LoadIw3Source(iw3Root);
        std::map<std::string, Reload> expected;
        for (const auto& name : names)
        {
            const auto* weapon = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>(name);
            REQUIRE(weapon);
            expected[name] = sourceReload(*weapon->Asset());
        }
        CHECK(expected.at("m40a3_mp").m_segmented);
        CHECK(expected.at("m40a3_mp").m_bolt_action);
        CHECK(expected.at("m40a3_mp").m_start_add == 1);
        CHECK(expected.at("m40a3_mp").m_ammo_add == 1);
        CHECK(!expected.at("dragunov_mp").m_segmented);
        CHECK(expected.at("dragunov_mp").m_start != 0);
        CHECK(expected.at("dragunov_mp").m_end != 0);
        CHECK(expected.at("winchester1200_mp").m_segmented);
        CHECK(expected.at("winchester1200_mp").m_ammo_add == 1);
        CHECK(expected.at("m1014_mp").m_segmented);
        CHECK(!expected.at("barrett_mp").m_segmented);
        CHECK(expected.at("barrett_mp").m_start_add == 1);

        for (const auto* shotgun : {"winchester1200_mp", "m1014_mp"})
        {
            INFO(shotgun);
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope,
                                        destination.m_context,
                                        stock.Stock(true).WithCapabilities(CapabilitiesWithout(porting::RuntimeCapability::IW4X_IW3_ADS_CROSSHAIR)));
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({shotgun});
            REQUIRE(!ported);
            CHECK(ported.error().find("its adsAimPitch: IW3 also moves the crosshair by it while aiming down the sight") != std::string::npos);
        }

        Destination destination(GameId::IW4, "mod", true);
        std::map<std::string, std::string> privateNames;
        {
            porting::AssetPorter porter(*source.m_scope, destination.m_context, iw4xStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>(names);
            if (!ported)
                FAIL(ported.error());
            for (const auto& name : names)
            {
                const auto privateName = porter.DestinationNameOf(IW3::ASSET_TYPE_WEAPON, name);
                privateNames[name] = privateName.value_or(name);
            }
            porter.Complete();
        }
        source.m_scope.reset();
        source.m_zone.reset();
        source.m_dependencies.clear();

        const auto loaded = WriteAndLoad(destination);
        for (const auto& name : names)
        {
            INFO(name);
            const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateNames.at(name));
            REQUIRE(weapon);
            const auto& complete = *weapon->Asset();
            const auto& def = *complete.weapDef;
            const Reload converted{
                complete.iClipSize,
                def.iReloadTime,
                def.iReloadEmptyTime,
                def.iReloadAddTime,
                def.iReloadStartTime,
                def.iReloadStartAddTime,
                def.iReloadEndTime,
                def.iReloadAmmoAdd,
                def.iReloadStartAdd,
                def.iRechamberBoltTime,
                def.bSegmentedReload,
                def.bBoltAction,
                def.bNoPartialReload,
            };
            CHECK(converted == expected.at(name));
            CHECK(def.noDualWield);
        }
    }

    TEST_CASE("An IW3 alt weapon graph converts whole under private names, keeps the IW3 pools and resolves every alt weapon after the source zones are "
              "gone",
              "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto iw4xStock = stock.Stock(true);

        struct Converted
        {
            std::string m_name;
            std::string m_alt;
            std::string m_ammo;
            std::string m_clip;
            int m_inventory;
            bool m_alt_mode_same_weapon;
            std::optional<WeaponCompatibility> m_compatibility;
        };

        const auto convert = [&](const std::vector<std::string>& roots, const std::vector<std::string>& graph)
        {
            auto source = LoadIw3Source(iw3Root);
            Destination destination(GameId::IW4, "mod", true);
            std::map<std::string, std::string> privateNames;
            {
                porting::AssetPorter porter(*source.m_scope, destination.m_context, iw4xStock);
                const auto ported = porter.PortPrivate<IW3::AssetWeapon>(roots);
                if (!ported)
                    FAIL(ported.error());
                for (const auto& name : graph)
                {
                    const auto privateName = porter.DestinationNameOf(IW3::ASSET_TYPE_WEAPON, name);
                    REQUIRE(privateName);
                    privateNames[name] = *privateName;
                }
                porter.Complete();
            }
            source.m_scope.reset();
            source.m_zone.reset();
            source.m_dependencies.clear();

            const auto loaded = WriteAndLoad(destination);
            std::map<std::string, Converted> converted;
            for (const auto& [name, privateName] : privateNames)
            {
                INFO(name);
                const auto* weapon = loaded->m_pools.GetAsset<IW4::AssetWeapon>(privateName);
                REQUIRE(weapon);
                const auto& complete = *weapon->Asset();
                CHECK(NameOf(complete.szInternalName) == privateName);
                converted[name] = Converted{
                    privateName,
                    std::string(NameOf(complete.szAltWeaponName)),
                    std::string(NameOf(complete.weapDef->szAmmoName)),
                    std::string(NameOf(complete.weapDef->szClipName)),
                    static_cast<int>(complete.weapDef->inventoryType),
                    complete.weapDef->altModeSameWeapon,
                    LoadedCompatibility(*loaded, privateName),
                };
            }

            auto weapons = 0uz;
            for (const auto* weapon : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            {
                if (!weapon->IsReference())
                    weapons++;
            }
            CHECK(weapons == graph.size());
            return converted;
        };

        const std::vector<std::string> launcherGraph{"gl_mp", "m16_gl_mp", "gl_m16_mp"};
        const auto forward = convert({"gl_mp"}, launcherGraph);
        const auto reversed = convert({"gl_m16_mp", "m16_gl_mp", "gl_mp"}, launcherGraph);
        const auto pair = convert({"m16_gl_mp"}, {"m16_gl_mp", "gl_m16_mp"});

        const auto altMode = EncodeWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW4, WeaponInventory::ALTMODE);
        const auto primary = EncodeWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW4, WeaponInventory::PRIMARY);
        REQUIRE(altMode);
        REQUIRE(primary);

        for (const auto* converted : {&forward, &reversed, &pair})
        {
            const auto& rifle = converted->at("m16_gl_mp");
            const auto& launcher = converted->at("gl_m16_mp");
            CHECK(rifle.m_name != "m16_gl_mp");
            CHECK(launcher.m_name != "gl_m16_mp");
            CHECK(rifle.m_name.starts_with("porting_iw3_"));
            CHECK(rifle.m_name.ends_with("_mp"));
            CHECK(launcher.m_name.ends_with("_mp"));
            CHECK(rifle.m_alt == launcher.m_name);
            CHECK(launcher.m_alt == rifle.m_name);
            CHECK(rifle.m_inventory == *primary);
            CHECK(launcher.m_inventory == *altMode);
            CHECK(!rifle.m_alt_mode_same_weapon);
            CHECK(!launcher.m_alt_mode_same_weapon);
            CHECK(rifle.m_ammo.starts_with("porting_iw3_ammo_"));
            CHECK(rifle.m_ammo != launcher.m_ammo);
            CHECK(rifle.m_clip != launcher.m_clip);
            REQUIRE(launcher.m_compatibility);
            CHECK(launcher.m_compatibility->m_iw3_missile_fire);
            REQUIRE(rifle.m_compatibility);
            CHECK(!rifle.m_compatibility->m_iw3_missile_fire);
        }

        for (const auto* converted : {&forward, &reversed})
        {
            const auto& single = converted->at("gl_mp");
            const auto& launcher = converted->at("gl_m16_mp");
            CHECK(single.m_name != "gl_mp");
            CHECK(single.m_alt == converted->at("m16_gl_mp").m_name);
            CHECK(single.m_ammo == launcher.m_ammo);
            CHECK(single.m_clip != launcher.m_clip);
        }

        for (const auto& name : launcherGraph)
        {
            INFO(name);
            CHECK(forward.at(name).m_name == reversed.at(name).m_name);
            CHECK(forward.at(name).m_alt == reversed.at(name).m_alt);
            CHECK(forward.at(name).m_ammo == reversed.at(name).m_ammo);
            CHECK(forward.at(name).m_clip == reversed.at(name).m_clip);
        }
        for (const auto* name : {"m16_gl_mp", "gl_m16_mp"})
        {
            INFO(name);
            CHECK(pair.at(name).m_ammo == forward.at(name).m_ammo);
            CHECK(pair.at(name).m_clip == forward.at(name).m_clip);
        }
    }

    TEST_CASE("A failure anywhere in an IW3 alt weapon graph refuses the whole graph and invalidates the destination zone",
              "[porting][iw3][iw4][weapon][iw4x][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const auto iw4xStock = stock.Stock(true);
        auto source = LoadIw3Source(iw3Root);

        for (const auto* root : {"gl_m16_mp", "rpg_mp"})
        {
            INFO(root);
            const auto original = stock.Stock(false);
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, original);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({root});
            REQUIRE(!ported);
            CHECK(ported.error().find("(\"missile_fire\"), which IW3 doesn't") != std::string::npos);
        }

        auto* launcher = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("gl_m16_mp");
        REQUIRE(launcher);
        const auto sticky = EncodeWeaponValue<WeaponStickinessEncoding>(WeaponGame::IW3, WeaponStickiness::ALL);
        REQUIRE(sticky);
        launcher->Asset()->stickiness = static_cast<decltype(launcher->Asset()->stickiness)>(*sticky);
        launcher->Asset()->timedDetonation = true;

        for (const auto* root : {"m16_gl_mp", "gl_mp", "gl_m16_mp"})
        {
            INFO(root);
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, iw4xStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({root});
            REQUIRE(!ported);
            CHECK(ported.error().find("stickiness") != std::string::npos);
            if (std::string_view(root) != "gl_m16_mp")
                CHECK(ported.error().find("its alt weapon") != std::string::npos);
            CHECK(!destination.m_zone->IsValid());
            const auto again = porter.PortPrivate<IW3::AssetWeapon>({"m4_mp"});
            CHECK(!again);
        }

        auto* rifle = source.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("m4_gl_mp");
        REQUIRE(rifle);
        rifle->Asset()->szAltWeaponName = "missing_gl_mp";
        {
            Destination destination(GameId::IW4, "mod", true);
            porting::AssetPorter porter(*source.m_scope, destination.m_context, iw4xStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>({"m4_gl_mp"});
            REQUIRE(!ported);
            CHECK(ported.error().find("its alt weapon \"missing_gl_mp\"") != std::string::npos);
            CHECK(!destination.m_zone->IsValid());
        }
    }

    TEST_CASE("The IW4 barrel is refused by IW3 for its stickiness, and a non-sticky item copy converts with its stun times omitted",
              "[porting][iw4][iw3][weapon][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw4Zones = fs::path(iw4Root) / "zone" / "english";
        const auto iw3Zones = fs::path(iw3Root) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> iw3Stock;
        std::vector<const Zone*> iw3StockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            iw3StockPointers.emplace_back(iw3Stock.emplace_back(LoadStockZone(iw3Zones, name)).get());
        const porting::DestinationStock destinationStock(iw3StockPointers);

        const auto resources = LoadResources(fs::path(iw4Root) / "main");
        std::vector<std::unique_ptr<Zone>> dependencies;
        std::vector<const Zone*> dependencyPointers;
        for (const auto& name : DependencyZones("common_mp"))
            dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw4Zones, name)).get());
        auto source = LoadStockZone(iw4Zones, "common_mp");
        const porting::SourceScope scope(*source, dependencyPointers, resources.get());

        for (const auto* name : {"barrel_mp", "nuke_mp"})
        {
            INFO(name);
            Destination destination(GameId::IW3, "mod", true);
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            const auto ported = porter.PortPrivate<IW4::AssetWeapon>({name});
            REQUIRE(!ported);
            CHECK(ported.error().find("stickiness \"Stick to all\"") != std::string::npos);
            CHECK(ported.error().find("stun") == std::string::npos);
        }

        auto* barrel = source->m_pools.GetAsset<IW4::AssetWeapon>("barrel_mp");
        REQUIRE(barrel);
        const auto& sourceDef = *barrel->Asset()->weapDef;
        CHECK(sourceDef.stunnedTimeBegin == 500);
        CHECK(sourceDef.stunnedTimeEnd == 500);
        barrel->Asset()->weapDef->stickiness = IW4::WEAPSTICKINESS_NONE;
        const auto item = EncodeWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW4, WeaponInventory::ITEM);
        REQUIRE(item);
        barrel->Asset()->weapDef->inventoryType = static_cast<IW4::weapInventoryType_t>(*item);

        Destination destination(GameId::IW3, "mod", true);
        std::string privateName;
        {
            porting::AssetPorter porter(scope, destination.m_context, destinationStock);
            const auto ported = porter.PortPrivate<IW4::AssetWeapon>({"barrel_mp"});
            if (!ported)
                FAIL(ported.error());
            privateName = (*ported)[0].second;
            CHECK(porter.RuntimeRequirements().empty());
            porter.Complete();
        }
        source.reset();
        dependencies.clear();

        const auto loaded = WriteAndLoad(destination);
        const auto* weapon = loaded->m_pools.GetAsset<IW3::AssetWeapon>(privateName);
        REQUIRE(weapon);
        const auto& converted = *weapon->Asset();
        CHECK(NameOf(converted.szInternalName) == privateName);
        CHECK(converted.stickiness == 0);
        CHECK(converted.inventoryType == *EncodeWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW3, WeaponInventory::ITEM));
        CHECK(converted.iClipSize == 1);
        CHECK(NameOf(converted.szAmmoName).starts_with("porting_iw4_ammo_"));
        CHECK(NameOf(converted.szClipName).starts_with("porting_iw4_clip_"));
        CHECK(NameOf(converted.szSharedAmmoCapName).starts_with("porting_iw4_cap_"));
        CHECK(converted.iSharedAmmoCap == 1);
        CHECK(converted.fAdsZoomFov == 65.0f);
        CHECK(converted.aimDownSight == 0);
        REQUIRE(converted.killIcon);
        CHECK(!NameOf(converted.killIcon->info.name).empty());
        CHECK(converted.bounceSound == nullptr);

        const auto stockSource = LoadIw3Source(iw3Root);
        const auto* stockWeapon = stockSource.m_zone->m_pools.GetAsset<IW3::AssetWeapon>("frag_grenade_mp");
        REQUIRE(stockWeapon);
        for (auto index = 0uz; index < std::extent_v<decltype(converted.szXAnims)>; index++)
        {
            INFO("animation " << index);
            CHECK((converted.szXAnims[index] != nullptr) == (stockWeapon->Asset()->szXAnims[index] != nullptr));
        }
    }

    TEST_CASE("IW4 variants sharing one definition convert to separate IW3 weapons that keep their pools after the source zones are gone",
              "[porting][iw4][iw3][weapon][ammo][stockzones]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        if (!iw3Root || !iw4Root)
            SKIP("OAT_IW3_PATH and OAT_IW4_PATH must be set");

        const auto iw4Zones = fs::path(iw4Root) / "zone" / "english";
        const auto iw3Zones = fs::path(iw3Root) / "zone" / "english";
        std::vector<std::unique_ptr<Zone>> iw3Stock;
        std::vector<const Zone*> iw3StockPointers;
        for (const auto* name : {"code_post_gfx_mp", "common_mp", "localized_common_mp", "localized_code_post_gfx_mp"})
            iw3StockPointers.emplace_back(iw3Stock.emplace_back(LoadStockZone(iw3Zones, name)).get());
        const porting::DestinationStock destinationStock(iw3StockPointers);

        const auto resources = LoadResources(fs::path(iw4Root) / "main");
        std::vector<std::unique_ptr<Zone>> dependencies;
        std::vector<const Zone*> dependencyPointers;
        for (const auto& name : DependencyZones("common_mp"))
            dependencyPointers.emplace_back(dependencies.emplace_back(LoadStockZone(iw4Zones, name)).get());
        auto source = LoadStockZone(iw4Zones, "common_mp");
        const porting::SourceScope scope(*source, dependencyPointers, resources.get());

        const auto item = EncodeWeaponValue<WeaponInventoryEncoding>(WeaponGame::IW4, WeaponInventory::ITEM);
        REQUIRE(item);
        for (const auto* name : {"barrel_mp", "nuke_mp"})
        {
            auto* asset = source->m_pools.GetAsset<IW4::AssetWeapon>(name);
            REQUIRE(asset);
            asset->Asset()->weapDef->stickiness = IW4::WEAPSTICKINESS_NONE;
            asset->Asset()->weapDef->inventoryType = static_cast<IW4::weapInventoryType_t>(*item);
        }

        const auto* barrel = source->m_pools.GetAsset<IW4::AssetWeapon>("barrel_mp");
        auto& memory = source->Memory();
        auto* variant = memory.Alloc<IW4::WeaponCompleteDef>();
        *variant = *barrel->Asset();
        variant->szInternalName = memory.Dup("barrel_b_mp");
        variant->iFireTime = barrel->Asset()->iFireTime + 50;
        REQUIRE(variant->weapDef == barrel->Asset()->weapDef);
        source->m_pools.AddAsset(
            IW4::ASSET_TYPE_WEAPON, "barrel_b_mp", variant, barrel->m_dependencies, barrel->m_used_script_strings, barrel->m_indirect_asset_references);
        const auto* nuke = source->m_pools.GetAsset<IW4::AssetWeapon>("nuke_mp");
        REQUIRE(nuke->Asset()->weapDef == barrel->Asset()->weapDef);
        auto* ownDef = memory.Alloc<IW4::WeaponDef>();
        *ownDef = *barrel->Asset()->weapDef;
        auto* own = memory.Alloc<IW4::WeaponCompleteDef>();
        *own = *barrel->Asset();
        own->szInternalName = memory.Dup("barrel_own_mp");
        own->weapDef = ownDef;
        source->m_pools.AddAsset(
            IW4::ASSET_TYPE_WEAPON, "barrel_own_mp", own, barrel->m_dependencies, barrel->m_used_script_strings, barrel->m_indirect_asset_references);
        const auto barrelFireTime = barrel->Asset()->iFireTime;

        struct Converted
        {
            int m_fire_time;
            std::string m_ammo;
            std::string m_clip;
            std::string m_cap;
            int m_cap_value;
        };

        const auto convert = [&](const std::vector<std::string>& names)
        {
            Destination destination(GameId::IW3, "mod", true);
            std::map<std::string, std::string> privateNames;
            {
                porting::AssetPorter porter(scope, destination.m_context, destinationStock);
                for (const auto& name : names)
                {
                    const auto ported = porter.PortPrivate<IW4::AssetWeapon>({name});
                    if (!ported)
                        FAIL(ported.error());
                    privateNames[name] = (*ported)[0].second;
                }
                CHECK(porter.RuntimeRequirements().empty());
                porter.Complete();
            }

            const auto loaded = WriteAndLoad(destination);
            std::map<std::string, Converted> converted;
            for (const auto& [name, privateName] : privateNames)
            {
                INFO(name);
                const auto* weapon = loaded->m_pools.GetAsset<IW3::AssetWeapon>(privateName);
                REQUIRE(weapon);
                const auto& def = *weapon->Asset();
                CHECK(NameOf(def.szInternalName) == privateName);
                converted[name] = Converted{
                    def.iFireTime,
                    std::string(NameOf(def.szAmmoName)),
                    std::string(NameOf(def.szClipName)),
                    std::string(NameOf(def.szSharedAmmoCapName)),
                    def.iSharedAmmoCap,
                };
            }
            return converted;
        };

        const auto forward = convert({"barrel_mp", "barrel_b_mp", "nuke_mp", "barrel_own_mp"});
        const auto reversed = convert({"barrel_own_mp", "nuke_mp", "barrel_b_mp", "barrel_mp"});

        {
            auto conflicting = CreateSourceZone(GameId::IW3, "conflicting_stock");
            auto* weapon = conflicting->Memory().Alloc<IW3::WeaponDef>();
            weapon->szInternalName = "stock_mp";
            auto upper = forward.at("barrel_mp").m_clip;
            std::ranges::transform(upper, upper.begin(), ::toupper);
            weapon->szAmmoName = "stock_mp";
            weapon->szClipName = conflicting->Memory().Dup(upper.c_str());
            weapon->szSharedAmmoCapName = "";
            conflicting->m_pools.AddAsset(IW3::ASSET_TYPE_WEAPON, "stock_mp", weapon, {}, {}, {});
            auto pointers = iw3StockPointers;
            pointers.emplace_back(conflicting.get());
            const porting::DestinationStock conflictingStock(pointers, nullptr, iw3StockPointers);

            Destination destination(GameId::IW3, "mod", true);
            porting::AssetPorter porter(scope, destination.m_context, conflictingStock);
            const auto ported = porter.PortPrivate<IW4::AssetWeapon>({"barrel_mp"});
            REQUIRE(!ported);
            CHECK(ported.error().find(std::format("its ammunition pool \"{}\" is already a pool of IW3 weapon \"stock_mp\"", forward.at("barrel_mp").m_clip))
                  != std::string::npos);
        }

        source.reset();
        dependencies.clear();

        for (const auto* converted : {&forward, &reversed})
        {
            const auto& a = converted->at("barrel_mp");
            const auto& b = converted->at("barrel_b_mp");
            const auto& nuke = converted->at("nuke_mp");
            const auto& other = converted->at("barrel_own_mp");
            CHECK(a.m_fire_time == barrelFireTime);
            CHECK(b.m_fire_time == barrelFireTime + 50);
            CHECK(a.m_ammo == b.m_ammo);
            CHECK(a.m_clip == b.m_clip);
            CHECK(a.m_ammo == nuke.m_ammo);
            CHECK(a.m_clip == nuke.m_clip);
            CHECK(a.m_ammo != a.m_clip);
            CHECK(a.m_cap == b.m_cap);
            CHECK(a.m_cap == nuke.m_cap);
            CHECK(a.m_cap.starts_with("porting_iw4_cap_"));
            CHECK(a.m_cap_value == 1);
            CHECK(other.m_ammo != a.m_ammo);
            CHECK(other.m_clip != a.m_clip);
            CHECK(other.m_cap == a.m_cap);
            CHECK(other.m_cap_value == 1);
        }

        for (const auto* name : {"barrel_mp", "barrel_b_mp", "nuke_mp", "barrel_own_mp"})
        {
            INFO(name);
            CHECK(forward.at(name).m_ammo == reversed.at(name).m_ammo);
            CHECK(forward.at(name).m_clip == reversed.at(name).m_clip);
            CHECK(forward.at(name).m_cap == reversed.at(name).m_cap);
        }
    }

    TEST_CASE("A stock IW3 weapon exports privately to an IW4x mod", "[.ingame][porting][iw3][iw4][weapon]")
    {
        const auto* iw3Root = std::getenv("OAT_IW3_PATH");
        const auto* iw4Root = std::getenv("OAT_IW4_PATH");
        const auto* modDirectory = std::getenv("OAT_INGAME_MOD_DIR");
        if (!iw3Root || !iw4Root || !modDirectory)
            SKIP("OAT_IW3_PATH, OAT_IW4_PATH and OAT_INGAME_MOD_DIR must be set");

        const auto stock = LoadIw4Stock(fs::path(iw4Root) / "zone" / "english");
        const std::string weaponList = std::getenv("OAT_INGAME_WEAPON") ? std::getenv("OAT_INGAME_WEAPON") : "frag_grenade_mp";
        std::vector<std::string> weaponNames;
        for (const auto part : std::views::split(weaponList, ','))
            weaponNames.emplace_back(std::string_view(part));
        const auto destinationStock = stock.Stock(true);
        Destination destination(GameId::IW4, "mod", true);
        {
            auto source = LoadIw3Source(iw3Root);
            porting::AssetPorter porter(source.m_scope->WithEngineDefaults(), destination.m_context, destinationStock);
            const auto ported = porter.PortPrivate<IW3::AssetWeapon>(weaponNames);
            if (!ported)
                FAIL(ported.error());
            for (const auto& [from, to] : *ported)
                std::cout << std::format("PRIVATE {} {}\n", from, to);
            for (const auto& requirement : porter.RuntimeRequirements())
                std::cout << std::format("REQUIRES {} {}\n", porting::RuntimeCapabilityName(requirement.m_capability), requirement.m_asset_name);

            porter.Complete();
        }

        const auto loaded = WriteAndLoad(destination);
        const auto zonePath = oat::paths::GetTempDirectory("ObjPortingTests") / "mod.ff";
        fs::create_directories(modDirectory);
        fs::copy_file(zonePath, fs::path(modDirectory) / "mod.ff", fs::copy_options::overwrite_existing);
        if (const auto* iwd = destination.m_out.GetMockedFile("mod.iwd"))
        {
            std::ofstream stream(fs::path(modDirectory) / "mod.iwd", std::ios::binary);
            stream.write(reinterpret_cast<const char*>(iwd->m_data.data()), static_cast<std::streamsize>(iwd->m_data.size()));
        }
        for (const auto* rawFile : loaded->m_pools.PoolAssets<IW4::AssetRawFile>())
            std::cout << std::format("RECORD {}\n{}", rawFile->m_name, std::string_view(rawFile->Asset()->data.buffer, rawFile->Asset()->len));
        for (const auto* weapon : loaded->m_pools.PoolAssets<IW4::AssetWeapon>())
            std::cout << std::format("WEAPON {} alt \"{}\" ammo {} clip name {} clip {} drop {}..{} pct {}..{}\n",
                                     weapon->m_name,
                                     NameOf(weapon->Asset()->szAltWeaponName),
                                     NameOf(weapon->Asset()->weapDef->szAmmoName),
                                     NameOf(weapon->Asset()->weapDef->szClipName),
                                     weapon->Asset()->iClipSize,
                                     weapon->Asset()->weapDef->ammoDropStockMin,
                                     weapon->Asset()->ammoDropStockMax,
                                     weapon->Asset()->weapDef->ammoDropClipPercentMin,
                                     weapon->Asset()->weapDef->ammoDropClipPercentMax);
    }
} // namespace
