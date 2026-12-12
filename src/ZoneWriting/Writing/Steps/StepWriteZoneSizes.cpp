#include "StepWriteZoneSizes.h"

#include <cstdint>
#include <utility>

StepWriteZoneSizes::StepWriteZoneSizes(StepWriteZoneContentToMemory* memory, std::function<uint32_t()> externalSize)
    : m_memory(memory),
      m_external_size(std::move(externalSize))
{
}

void StepWriteZoneSizes::PerformStep(ZoneWriter* zoneWriter, IWritingStream* stream)
{
    const auto totalSize = static_cast<uint32_t>(m_memory->GetData()->m_total_size);
    const auto externalSize = m_external_size ? m_external_size() : 0u;

    stream->Write(&totalSize, sizeof(totalSize));
    stream->Write(&externalSize, sizeof(externalSize));
}
