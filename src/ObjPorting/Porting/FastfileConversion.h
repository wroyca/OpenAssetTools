#pragma once

#include "ConversionPlan.h"
#include "RuntimeCapability.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace porting
{
    enum class ConversionMode : std::uint8_t
    {
        ROOTS,
        FASTFILE,
    };

    enum class EntryOutcome : std::uint8_t
    {
        CONVERTED,
        WORLD,
        STOCK,
        DESTINATION_RULE,
        REGENERATED,
        OPTIONAL,
        REFERENCE,
        UNSUPPORTED,
        FAILED,
        NOT_ATTEMPTED,
    };

    [[nodiscard]] const char* EntryOutcomeName(EntryOutcome outcome);

    struct EntryAccount
    {
        asset_type_t m_type;
        std::string m_name;
        bool m_reference;
        EntryOutcome m_outcome;
        std::string m_destination_name;
        std::string m_detail;
    };

    struct IdentityMapping
    {
        asset_type_t m_type;
        std::string m_source_name;
        std::string m_destination_name;
        std::string m_limitation;
    };

    struct SourceMetadata
    {
        asset_type_t m_type;
        std::string m_name;
        std::string m_kind;
        std::string m_contents;
    };

    struct CapabilityRecord
    {
        RuntimeCapability m_capability;
        RuntimeSide m_side;
        bool m_world;
        bool m_checked_before_use;
        asset_type_t m_asset_type;
        std::string m_asset_name;
    };

    struct ConversionResult
    {
        bool m_success = false;
        std::vector<ConversionDiagnostic> m_diagnostics;
        std::vector<ConversionDiagnostic> m_preflight;
        std::vector<EntryAccount> m_entries;
        std::vector<IdentityMapping> m_private_identities;
        std::vector<CapabilityRecord> m_capabilities;
        std::vector<SourceMetadata> m_source_metadata;
        ConversionPlan m_plan;
        std::string m_bsp_name;
    };

    [[nodiscard]] ConversionDiagnostic ClassifyFailure(const std::string& message);

    [[nodiscard]] std::vector<CapabilityRecord> CapabilityManifest(const std::vector<RuntimeRequirement>& requirements,
                                                                   const std::function<bool(const RuntimeRequirement&)>& isWorld);
} // namespace porting
