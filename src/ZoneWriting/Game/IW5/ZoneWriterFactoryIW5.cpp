#include "ZoneWriterFactoryIW5.h"

#ifdef ARCH_x64
#include "ContentWriterIW5.h"
#endif
#include "Game/IW5/GameIW5.h"
#include "Game/IW5/IW5.h"
#include "Game/IW5/ZoneConstantsIW5.h"
#include "OutputProcessorAuthedBlocksIW5.h"
#include "Utils/ClassUtils.h"
#include "Utils/Logging/Log.h"
#include "Writing/Processor/OutputProcessorDeflate.h"
#include "Writing/Steps/StepAddOutputProcessor.h"
#include "Writing/Steps/StepWriteTimestamp.h"
#include "Writing/Steps/StepWriteXBlockSizes.h"
#include "Writing/Steps/StepWriteZero.h"
#include "Writing/Steps/StepWriteZoneContentToFile.h"
#include "Writing/Steps/StepWriteZoneContentToMemory.h"
#include "Writing/Steps/StepWriteZoneHeader.h"
#include "Writing/Steps/StepWriteZoneSizes.h"

#include <cstdint>
#include <cstring>
#include <vector>

using namespace IW5;

namespace
{
    void SetupBlocks(ZoneWriter& writer)
    {
#define XBLOCK_DEF(name, type) std::make_unique<XBlock>(STR(name), name, type)

        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_TEMP, XBlockType::BLOCK_TYPE_TEMP));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_PHYSICAL, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_RUNTIME, XBlockType::BLOCK_TYPE_RUNTIME));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_VIRTUAL, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_LARGE, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_CALLBACK, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_VERTEX, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_INDEX, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(XFILE_BLOCK_SCRIPT, XBlockType::BLOCK_TYPE_NORMAL));

#undef XBLOCK_DEF
    }

    uint32_t ExternalSize(const Zone& zone)
    {
        uint32_t size = 0u;
        for (const auto* assetInfo : zone.m_pools)
        {
            if (assetInfo->m_type != ASSET_TYPE_IMAGE || assetInfo->IsReference())
                continue;

            const auto* image = static_cast<const GfxImage*>(assetInfo->m_ptr);
            const auto* loadDef = image->texture.loadDef;
            if (loadDef && loadDef->resourceSize == 0 && image->category != IMG_CATEGORY_WATER)
                size += static_cast<uint32_t>(image->cardMemory.platform[0]);
        }

        return size;
    }

    ZoneHeader CreateHeader(const bool isSigned)
    {
        ZoneHeader header{};
        header.m_version = ZoneConstants::ZONE_VERSION;

        memcpy(header.m_magic, isSigned ? ZoneConstants::MAGIC_SIGNED_INFINITY_WARD : ZoneConstants::MAGIC_UNSIGNED, sizeof(ZoneHeader::m_magic));

        return header;
    }

    class StepWriteBytes final : public IWritingStep
    {
    public:
        explicit StepWriteBytes(std::vector<std::uint8_t> bytes)
            : m_bytes(std::move(bytes))
        {
        }

        void PerformStep(ZoneWriter* zoneWriter, IWritingStream* stream) override
        {
            stream->Write(m_bytes.data(), m_bytes.size());
        }

    private:
        std::vector<std::uint8_t> m_bytes;
    };
} // namespace

namespace IW5
{
#ifndef ARCH_x64
    std::unique_ptr<ZoneWriter> ZoneWriterFactory::CreateWriter([[maybe_unused]] const Zone& zone) const
    {
        con::error("Writing IW5 zones needs a 64 bit build: its pointers are 8 bytes wide.");
        return nullptr;
    }
#else
    std::unique_ptr<ZoneWriter> ZoneWriterFactory::CreateWriter(const Zone& zone) const
    {
        auto writer = std::make_unique<ZoneWriter>();

        SetupBlocks(*writer);

        auto contentInMemory = std::make_unique<StepWriteZoneContentToMemory>(std::make_unique<ContentWriter>(zone),
                                                                              zone,
                                                                              ZoneConstants::POINTER_BIT_COUNT,
                                                                              ZoneConstants::OFFSET_BLOCK_BIT_COUNT,
                                                                              ZoneConstants::OFFSET_BIT_COUNT,
                                                                              ZoneConstants::INSERT_BLOCK);
        auto* contentInMemoryPtr = contentInMemory.get();
        writer->AddWritingStep(std::move(contentInMemory));

        const auto isSigned = !zone.m_signature.empty();
        writer->AddWritingStep(std::make_unique<StepWriteZoneHeader>(CreateHeader(isSigned)));

        writer->AddWritingStep(std::make_unique<StepWriteBytes>(std::vector<std::uint8_t>{1u}));
        if (zone.m_timestamp.size() == 8u)
            writer->AddWritingStep(std::make_unique<StepWriteBytes>(zone.m_timestamp));
        else
            writer->AddWritingStep(std::make_unique<StepWriteTimestamp>());

        if (isSigned)
            writer->AddWritingStep(std::make_unique<StepAddOutputProcessor>(std::make_unique<OutputProcessorAuthedBlocks>(zone.m_name, zone.m_signature)));

        writer->AddWritingStep(
            std::make_unique<StepAddOutputProcessor>(std::make_unique<OutputProcessorDeflate>(OutputProcessorDeflate::DEFAULT_BUFFER_SIZE, 9)));

        writer->AddWritingStep(std::make_unique<StepWriteZoneSizes>(contentInMemoryPtr,
                                                                    [&zone]
                                                                    {
                                                                        return ExternalSize(zone);
                                                                    }));
        writer->AddWritingStep(std::make_unique<StepWriteXBlockSizes>(zone));

        writer->AddWritingStep(std::make_unique<StepWriteZoneContentToFile>(contentInMemoryPtr));

        return writer;
    }
#endif
} // namespace IW5
