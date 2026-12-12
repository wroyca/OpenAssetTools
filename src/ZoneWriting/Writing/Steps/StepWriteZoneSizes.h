#pragma once
#include "StepWriteZoneContentToMemory.h"
#include "Writing/IWritingStep.h"

#include <cstdint>
#include <functional>

class StepWriteZoneSizes final : public IWritingStep
{
    StepWriteZoneContentToMemory* m_memory;
    std::function<uint32_t()> m_external_size;

public:
    explicit StepWriteZoneSizes(StepWriteZoneContentToMemory* memory, std::function<uint32_t()> externalSize = {});

    void PerformStep(ZoneWriter* zoneWriter, IWritingStream* stream) override;
};
