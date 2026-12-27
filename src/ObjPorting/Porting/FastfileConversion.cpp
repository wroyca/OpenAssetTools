#include "FastfileConversion.h"

#include <algorithm>
#include <array>
#include <regex>
#include <utility>

using namespace porting;

const char* porting::EntryOutcomeName(const EntryOutcome outcome)
{
    switch (outcome)
    {
    case EntryOutcome::CONVERTED:
        return "converted";
    case EntryOutcome::WORLD:
        return "world";
    case EntryOutcome::STOCK:
        return "stock";
    case EntryOutcome::DESTINATION_RULE:
        return "destination rule";
    case EntryOutcome::REGENERATED:
        return "regenerated";
    case EntryOutcome::OPTIONAL:
        return "optional";
    case EntryOutcome::REFERENCE:
        return "reference";
    case EntryOutcome::UNSUPPORTED:
        return "unsupported";
    case EntryOutcome::FAILED:
        return "failed";
    case EntryOutcome::NOT_ATTEMPTED:
        return "not attempted";
    }
    return "unknown";
}

ConversionDiagnostic porting::ClassifyFailure(const std::string& message)
{
    static const std::array<std::pair<const char*, FailureKind>, 17> MARKERS{
        {
         {"no zone of the source scope contains", FailureKind::MISSING_SOURCE},
         {"is not among the resources of the source scope", FailureKind::MISSING_SOURCE},
         {"the source scope has no resources", FailureKind::MISSING_SOURCE},
         {"which no source zone holds", FailureKind::MISSING_SOURCE},
         {"no zone of the destination stock contains", FailureKind::MISSING_DESTINATION_STOCK},
         {"which no zone of the destination stock contains", FailureKind::MISSING_DESTINATION_STOCK},
         {"aren't among the destination stock resources", FailureKind::MISSING_DESTINATION_STOCK},
         {"would replace", FailureKind::DESTINATION_NAME_CONFLICT},
         {"is already the port of", FailureKind::DESTINATION_NAME_CONFLICT},
         {"is reserved for", FailureKind::DESTINATION_NAME_CONFLICT},
         {"already contains", FailureKind::DESTINATION_NAME_CONFLICT},
         {"which the destination's file system holds", FailureKind::DESTINATION_NAME_CONFLICT},
         {"the destination stock already has", FailureKind::DESTINATION_NAME_CONFLICT},
         {"which the destination doesn't provide", FailureKind::INCOMPATIBLE_CAPABILITY},
         {"characters IW4 allows", FailureKind::DESTINATION_NAME_LIMIT},
         {"characters IW3 allows", FailureKind::DESTINATION_NAME_LIMIT},
         {"is longer than the", FailureKind::DESTINATION_NAME_LIMIT},
         }
    };

    auto kind = FailureKind::UNSUPPORTED_SOURCE;
    auto innermost = std::string::npos;
    for (const auto& [marker, markerKind] : MARKERS)
    {
        const auto position = message.rfind(marker);
        if (position != std::string::npos && (innermost == std::string::npos || position > innermost))
        {
            innermost = position;
            kind = markerKind;
        }
    }

    ConversionDiagnostic diagnostic{kind, message, {}};
    static const std::regex PORTED(R"re(Could not port ([A-Z0-9]+ [a-z_]+ "[^"]*" of zone "[^"]*"))re");
    for (auto match = std::sregex_iterator(message.begin(), message.end(), PORTED); match != std::sregex_iterator(); ++match)
    {
        auto step = (*match)[1].str();
        if (diagnostic.m_path.empty() || diagnostic.m_path.back() != step)
            diagnostic.m_path.emplace_back(std::move(step));
    }
    return diagnostic;
}

std::vector<CapabilityRecord> porting::CapabilityManifest(const std::vector<RuntimeRequirement>& requirements,
                                                         const std::function<bool(const RuntimeRequirement&)>& isWorld)
{
    std::vector<CapabilityRecord> manifest;
    for (const auto& requirement : requirements)
    {
        CapabilityRecord record{
            .m_capability = requirement.m_capability,
            .m_side = RuntimeCapabilitySide(requirement.m_capability),
            .m_world = isWorld && isWorld(requirement),
            .m_checked_before_use = RuntimeCapabilityCheckedBeforeUse(requirement.m_capability),
            .m_asset_type = requirement.m_asset_type,
            .m_asset_name = requirement.m_asset_name,
        };
        const auto known = std::ranges::any_of(manifest,
                                               [&record](const CapabilityRecord& other)
                                               {
                                                   return other.m_capability == record.m_capability && other.m_asset_type == record.m_asset_type
                                                          && other.m_asset_name == record.m_asset_name;
                                               });
        if (!known)
            manifest.emplace_back(std::move(record));
    }
    std::ranges::stable_sort(manifest,
                             [](const CapabilityRecord& a, const CapabilityRecord& b)
                             {
                                 return std::make_pair(a.m_capability, a.m_asset_name) < std::make_pair(b.m_capability, b.m_asset_name);
                             });
    return manifest;
}
