#include "ScriptApi.h"

#include "ScriptBuiltins.h"

#include <algorithm>
#include <array>
#include <format>

namespace porting::iw3_iw4
{
    namespace
    {
        struct EstablishedBuiltin
        {
            std::string_view m_name;
            bool m_method;
            BuiltinCorrespondence m_correspondence;
            std::string_view m_evidence;
        };

        constexpr std::array ESTABLISHED_BUILTINS{
            EstablishedBuiltin{
                               "ambientplay",            false,
                               BuiltinCorrespondence::SAME,
                               "IW3 0x4CDE60 and IW4 0x14017E190 read the alias (string 0) and an optional fade time (float 1, at least 0); IW4 reads a further "
                "optional float 2"                                                                                                                                                      },
            EstablishedBuiltin{"anglestoright",          false, BuiltinCorrespondence::SAME,    "IW3 0x4CD1B0 and IW4 0x14017D200 read one vector and return one vector"                },
            EstablishedBuiltin{"anglestoup",             false, BuiltinCorrespondence::SAME,    "IW3 0x4CD170 and IW4 0x14017D1B0 read one vector and return one vector"                },
            EstablishedBuiltin{"distance",               false, BuiltinCorrespondence::SAME,    "IW3 0x4CCB40 and IW4 0x14017CD40 read two vectors and return a float"                  },
            EstablishedBuiltin{"distancesquared",        false, BuiltinCorrespondence::SAME,    "IW3 0x4CCC90 and IW4 0x14017CE10 read two vectors and return a float"                  },
            EstablishedBuiltin{"getent",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4DAE90 and IW4 0x1401A97E0 read a value and a key (strings 0 and 1) and return one entity or undefined"                                           },
            EstablishedBuiltin{"getentarray",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4DAF50 and IW4 0x1401A98C0 read a value and a key (strings 0 and 1) and return an array of entities"                                              },
            EstablishedBuiltin{"loadfx",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CE8C0 and IW4 0x14017EA20 read an effect name (string 0) and return its index; both refuse after the first wait"                                 },
            EstablishedBuiltin{"physicsexplosionsphere",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CF2C0 and IW4 0x14017F150 take exactly 4 parameters: origin (vector 0), outer radius (1), inner radius and "
                               "magnitude (floats 2 and 3); IW3 reads the outer radius as an int, IW4 as a float, which accepts an int"                                                 },
            EstablishedBuiltin{
                               "physicstrace",           false, BuiltinCorrespondence::SAME,    "IW3 0x4CBB90 and IW4 0x14017C1F0 read two vectors and return the end position"         },
            EstablishedBuiltin{"playfx",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CEAD0 and IW4 0x14017EA80 read an effect index (int 0), an origin (vector 1) and optional forward and up vectors "
                               "(2 and 3)"                                                                                                                                              },
            EstablishedBuiltin{"precachemodel",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CDB00 and IW4 0x14017D780 read a model name (string 0) and refuse after the first wait"                                                          },
            EstablishedBuiltin{"radiusdamage",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CE2F0 and IW4 0x14017E350 pass no inflictor to their common bodies (IW3 0x4CE1B0, IW4 0x140181B40), which read origin "
                               "(vector 0), range, maximum and minimum damage (floats 1 to 3), an optional attacker (entity 4) and optional means of death and "
                               "weapon"                                                                                                                                                 },
            EstablishedBuiltin{"radiusdamage",
                               true,                            BuiltinCorrespondence::SAME,
                               "IW3 0x4CE300 and IW4 0x14017E360 pass the receiving entity as the inflictor to the bodies the function form calls (IW3 "
                               "0x4CE1B0, IW4 0x140181B40)"                                                                                                                             },
            EstablishedBuiltin{"isdefined",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4C6A40 and IW4 0x140178180 read the type of parameter 0 and return 0 for undefined and for a reference to a freed "
                               "object (IW3 types 0x13 and from 0x16, IW4 0x15 and from 0x18, IW4's variable types sitting 2 higher), else 1"                                           },
            EstablishedBuiltin{"getdvar",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4C6BD0 and IW4 0x140178370 read a dvar name (string 0) and return its value as a string, \"\" when no dvar has that "
                               "name; IW4 also accepts a default (string 1), which an IW3 call doesn't pass"                                                                            },
            EstablishedBuiltin{"randomfloat",            false, BuiltinCorrespondence::SAME,    "IW3 0x4CBE10 and IW4 0x14017C520 read one float and return a float"                    },
            EstablishedBuiltin{
                               "randomfloatrange",       false, BuiltinCorrespondence::SAME,    "IW3 0x4CBF90 and IW4 0x14017C5A0 read two floats and return a float between them"      },
            EstablishedBuiltin{"randomint",              false, BuiltinCorrespondence::SAME,    "IW3 0x4CBD30 and IW4 0x14017C4D0 read one positive int and return an int"              },
            EstablishedBuiltin{"setminimap",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4D2660 and IW4 0x140180140 take 5 parameters and publish the material name (string 0) with the four "
                               "corner coordinates in the minimap config string (IW3 0x337, IW4 0x45A) as \"%s\" %f %f %f %f"                                                           },
            EstablishedBuiltin{
                               "setdvar",                false, BuiltinCorrespondence::SAME,    "IW3 0x4C6D90 and IW4 0x1401781F0 read the dvar name (string 0) and its value (1)"      },
            EstablishedBuiltin{"spawn",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4C7360 and IW4 0x140179EB0 read a classname (string 0), an origin (vector 1) and optional spawn flags (int 2)"                                    },
            EstablishedBuiltin{"vectordot",              false, BuiltinCorrespondence::SAME,    "IW3 0x4CCF40 and IW4 0x14017CFE0 read two vectors and return a float"                  },
            EstablishedBuiltin{
                               "vectornormalize",        false, BuiltinCorrespondence::SAME,    "IW3 0x4CCFC0 and IW4 0x14017D040 take exactly one vector and return one vector"        },
            EstablishedBuiltin{"vectortoangles",         false, BuiltinCorrespondence::SAME,    "IW3 0x4CD040 and IW4 0x14017D090 read one vector and return one vector"                },
            EstablishedBuiltin{"visionsetnaked",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x4CFB80 and IW4 0x1401A4880 read a vision set name (string 0) and an optional transition time (float 1)"                                           },
            EstablishedBuiltin{"setexpfog",
                               false,                           BuiltinCorrespondence::ADAPTED,
                               "IW3 0x4CF9C0 takes exactly 6 parameters (start, halfway distance, red, green, blue, transition time) and draws the fog at "
                               "full opacity; IW4 0x14017F590 takes 7 or 14 and reads the maximum opacity (float 5, 0 to 1, g_fogMaxOpacityReadOnly) before "
                               "the transition time, so the call gains a maximum opacity of 1 at index 5"                                                                               },
            EstablishedBuiltin{"assert",
                               false,                           BuiltinCorrespondence::SAME,
                               "a developer function in both (IW3 0x4C6920, IW4 0x140178160); outside /# #/ a call is an implicit developer block, "
                               "compiled only with developer_script (IW4 0x140210F3A)"                                                                                                  },
            EstablishedBuiltin{"assertex",
                               false,                           BuiltinCorrespondence::SAME,
                               "a developer function in both (IW3 0x4C6970, IW4 0x140178160), compiled only with developer_script"                                                      },
            EstablishedBuiltin{"assertmsg",
                               false,                           BuiltinCorrespondence::SAME,
                               "a developer function in both (IW3 0x4C69E0, IW4 0x140163DC0), compiled only with developer_script"                                                      },
            EstablishedBuiltin{"delete",                 true,  BuiltinCorrespondence::SAME,    "IW3 0x4C8C50 and IW4 0x14017BD90 take no parameters and free the entity"               },
            EstablishedBuiltin{"getorigin",              true,  BuiltinCorrespondence::SAME,    "IW3 0x4C8590 and IW4 0x1401A3150 return the entity's origin"                           },
            EstablishedBuiltin{"hide",                   true,  BuiltinCorrespondence::SAME,    "IW3 0x4C8F60 and IW4 0x1401A3630 take no parameters and hide the entity"               },
            EstablishedBuiltin{"playsound",              true,  BuiltinCorrespondence::SAME,    "IW3 0x4C88B0 and IW4 0x1401A3210 take one sound alias name (string 0)"                 },
            EstablishedBuiltin{
                               "setcandamage",           true,  BuiltinCorrespondence::SAME,    "IW3 0x4D5490 and IW4 0x1401839B0 take exactly one int, whether the entity takes damage"},
            EstablishedBuiltin{"notsolid",
                               true,                            BuiltinCorrespondence::SAME,
                               "IW3 0x4D5740 and IW4 0x1401840A0 accept the same four entity classes, return early for one of them (IW3 prints a warning "
                               "there, IW4 doesn't), clear the contents, set the nonsolid flag for all but one class and relink the entity"                                             },
            EstablishedBuiltin{"spawnstruct",
                               false,                           BuiltinCorrespondence::SAME,
                               "IW3 0x51E6C0 and IW4 0x140227A40 allocate an empty struct object and return a reference to it"                                                          },
            EstablishedBuiltin{"setmodel",               true,  BuiltinCorrespondence::SAME,    "IW3 0x4C8D00 and IW4 0x140179E50 read a model name (string 0)"                         },
            EstablishedBuiltin{"attach",
                               true,                            BuiltinCorrespondence::SAME,
                               "IW3 0x4C7910 and IW4 0x14017A080 (body 0x140181680) read a model name (string 0), an optional tag (lowercase string 1, "
                               "else empty) and an optional ignore collision flag (int 2, else 0), refuse a model already attached to the tag and attach it"                            },
            EstablishedBuiltin{"setviewmodel",
                               true,                            BuiltinCorrespondence::SAME,
                               "IW3 0x4A8C70 and IW4 0x1401654F0 accept only a player, read a model name (string 0), refuse an empty one and store its "
                               "model index in the player state"                                                                                                                        },
        };

        const std::vector<SharedFunctionRule> SHARED_FUNCTIONS{
            {"maps/mp/_load.gsc",
             "main",                                                   SharedFunctionUse::CALL,
             "the level script's entry into the multiplayer lifecycle in both games (every stock map's main calls it); IW4's version sets up the "
             "services IW4's game types require; the services IW3's version adds are checked separately (ScriptCompatibility.md)"                                               },
            {"maps/mp/_compass.gsc",
             "setupminimap",                                           SharedFunctionUse::CALL,
             "the bodies differ only in reading the aspect ratio from level.requiredMapAspectRatio, which IW4's _load sets from the same dvar "
             "scr_RequiredMapAspectratio, and IW4 adds level.mapSize"                                                                                                           },
            {"maps/mp/gametypes/_shellshock.gsc", "barrel_earthquake", SharedFunctionUse::CALL,                   "token-identical bodies (PlayRumbleOnPosition and earthquake)"},
            {"maps/mp/_utility.gsc",
             "createoneshoteffect",                                    SharedFunctionUse::CREATEFX_CLIENT_FORMAT,
             "IW4's createfx client format names common_scripts\\utility::createOneshotEffect, whose body is token-identical apart from the path of "
             "createEffect, itself token-identical in common_scripts\\_createfx; the client parsers (IW3 0x422FF0, IW4 0x1400CC260) read the same keys"                         },
            {"maps/mp/_createfx.gsc",
             "createloopsound",                                        SharedFunctionUse::CREATEFX_CLIENT_FORMAT,
             "token-identical to IW4's common_scripts\\_createfx::createLoopSound; the client parsers (IW3 0x422DF0, IW4 0x1400CC740) read the same "
             "keys"                                                                                                                                                             },
        };

        const std::vector<LifecycleService> LIFECYCLE_SERVICES{
            {"minefields",     {{{"maps/mp/_minefields.gsc", "minefields"}, {"maps/mp/_minefields.gsc", "minefields"}}}, {"minefield"},             {}},
            {"shutters",
             {{{"maps/mp/_shutter.gsc", "main"}, {"maps/mp/_shutter.gsc", "main"}}},
             {"wire", "shutter_left", "shutter_right", "shutter_left_open", "shutter_right_open", "shutter_left_closed", "shutter_right_closed"},
             {}                                                                                                                                       },
            {"destructables",  {{{"maps/mp/_destructables.gsc", "init"}, {"maps/mp/_destructables.gsc", "init"}}},       {"destructable"},          {}},
            {"lanterns",       {{{"maps/mp/_load.gsc", "lanterns"}, {"maps/mp/_load.gsc", "lanterns"}}},                 {"lantern_glowfx_origin"}, {}},
            {"global effects",
             {{{"maps/mp/_global_fx.gsc", "main"}, {"maps/mp/_global_fx.gsc", "main"}}},
             {"barrel_firefx_origin",
              "ch_streetlight_02_fx_origin",
              "me_streetlight_01_fx_origin",
              "ch_street_light_01_on",
              "highway_lamp_post",
              "cs_cargoship_spotlight_on_fx_origin",
              "me_dumpster_fire_fx_origin",
              "com_tires_burning01_fx_origin",
              "icbm_powerlinetower_fx_origin"},
             {}                                                                                                                                       },
            {"exploders",
             {{{"maps/mp/_load.gsc", "setupexploders"}, {"maps/mp/_load.gsc", "setupexploders"}},
              {{"maps/mp/_load.gsc", "exploder_load"}, {"maps/mp/_load.gsc", "exploder_load"}}},
             {},
             {"script_exploder", "script_prefab_exploder"}                                                                                            },
        };
    } // namespace

    BuiltinRule Iw3BuiltinRule(const std::string_view name, const bool method)
    {
        for (const auto& established : ESTABLISHED_BUILTINS)
        {
            if (established.m_name == name && established.m_method == method)
                return BuiltinRule{established.m_correspondence, false, established.m_evidence};
        }

        const auto iw3 = method ? IsIw3Method(name) : IsIw3Function(name);
        const auto iw4 = method ? IsIw4Method(name) : IsIw4Function(name);
        if (!iw3)
            return BuiltinRule{BuiltinCorrespondence::UNKNOWN, false, "IW3 defines no builtin of that name and kind"};
        if (!iw4)
            return BuiltinRule{BuiltinCorrespondence::IW3_ONLY, false, "IW3 defines it and IW4 doesn't"};
        return BuiltinRule{BuiltinCorrespondence::UNESTABLISHED, false, "both define it, and their correspondence is not established"};
    }

    std::string_view BuiltinCorrespondenceName(const BuiltinCorrespondence correspondence)
    {
        switch (correspondence)
        {
        case BuiltinCorrespondence::SAME:
            return "same";
        case BuiltinCorrespondence::ADAPTED:
            return "adapted";
        case BuiltinCorrespondence::IW3_ONLY:
            return "iw3only";
        case BuiltinCorrespondence::UNESTABLISHED:
            return "unestablished";
        case BuiltinCorrespondence::UNKNOWN:
            return "unknown";
        }
        return "unknown";
    }

    std::expected<std::vector<ScriptEdit>, std::string> AdaptBuiltinCall(const ScriptAnalysis& analysis, const ScriptCall& call)
    {
        if (call.m_name != "setexpfog" || call.m_method)
            return std::vector<ScriptEdit>{};
        if (call.m_arguments.size() != 6u)
        {
            return std::unexpected(std::format(
                "line {} calls setExpFog with {} parameters, and IW3 accepts only 6, which the converter adapts", call.m_line, call.m_arguments.size()));
        }
        const auto& t = analysis.m_tokens;
        const auto [first, end] = call.m_arguments[4];
        if (first >= end)
            return std::unexpected(std::format("line {} passes setExpFog an empty parameter", call.m_line));
        const auto& last = t[end - 1u];
        return std::vector<ScriptEdit>{
            ScriptEdit{last.m_offset + last.m_length, 0u, ", 1"}
        };
    }

    const SharedFunctionRule* Iw3SharedFunctionRule(const std::string_view path, const std::string_view function)
    {
        for (const auto& rule : SHARED_FUNCTIONS)
        {
            if (rule.m_path == path && rule.m_function == function)
                return &rule;
        }
        return nullptr;
    }

    const std::vector<SharedFunctionRule>& Iw3SharedFunctionRules()
    {
        return SHARED_FUNCTIONS;
    }

    bool IsDevelopmentEntryPoint(const std::string_view path, const std::string_view function)
    {
        return path == "maps/mp/_createfx.gsc" && function == "createfx";
    }

    const std::vector<LifecycleService>& Iw3LifecycleServices()
    {
        return LIFECYCLE_SERVICES;
    }

    std::expected<std::string, std::string> Iw4xCharacterSet(const std::string_view team, const std::string_view faction, const std::string_view soldierType)
    {
        struct CharacterSet
        {
            std::string_view m_team;
            std::string_view m_soldier_type;
            std::vector<std::string_view> m_factions;
            std::string_view m_set;
        };

        static const std::vector<CharacterSet> SETS{
            {"allies", "desert",   {"marines"},       "iw3_usmc_desert"      },
            {"allies", "urban",    {"sas"},           "iw3_sas_urban"        },
            {"allies", "woodland", {"sas"},           "iw3_sas_woodland"     },
            {"axis",   "desert",   {"opfor", "arab"}, "iw3_opfor_desert"     },
            {"axis",   "urban",    {"russian"},       "iw3_spetsnaz_urban"   },
            {"axis",   "woodland", {"russian"},       "iw3_spetsnaz_woodland"},
        };

        for (const auto& set : SETS)
        {
            if (set.m_team != team || set.m_soldier_type != soldierType)
                continue;
            if (std::ranges::find(set.m_factions, faction) == set.m_factions.end())
                return std::unexpected(std::format(R"(IW3 dresses its {} as {} soldiers, which belong to no "{}" faction)", team, soldierType, faction));
            return std::string(set.m_set);
        }
        return std::unexpected(std::format(R"(IW3 has no {} soldier type "{}")", team, soldierType));
    }
} // namespace porting::iw3_iw4
