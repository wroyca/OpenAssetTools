#pragma once

#include "Game/IW4/IW4.h"
#include "World/WorldJsonCommon.h"

#include <nlohmann/json.hpp>

namespace map_ents
{
    [[nodiscard]] inline nlohmann::json CreateTriggersJsonIW4(const IW4::MapTriggers& triggers)
    {
        return nlohmann::json{
            {"models",
             world::Array(triggers.models,
             triggers.count,
             [](const IW4::TriggerModel& model)
                          {
                              return nlohmann::json{
                                  {                                "contents",                model.contents},
                                  { "hullCount", model.hullCount},
                                  {"firstHull", model.firstHull},
                              };
                          })},
            {"hulls",
             world::Array(triggers.hulls,
             triggers.hullCount,
             [](const IW4::TriggerHull& hull)
                          {
                              return nlohmann::json{
                                  {"bounds", world::Bounds(hull.bounds)},
                                  {"contents", hull.contents},
                                  {"slabCount", hull.slabCount},
                                  {"firstSlab", hull.firstSlab},
                              };
                          })},
            {"slabs",
             world::Array(triggers.slabs,
             triggers.slabCount,
             [](const IW4::TriggerSlab& slab)
                          {
                              return nlohmann::json{
                                  {"dir", world::Vec3(slab.dir)},
                                  {"midPoint", slab.midPoint},
                                  {"halfSize", slab.halfSize},
                              };
                          })},
        };
    }
} // namespace map_ents
