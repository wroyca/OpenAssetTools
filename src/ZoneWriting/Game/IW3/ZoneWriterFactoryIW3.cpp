#include "ZoneWriterFactoryIW3.h"

#include "ContentWriterIW3.h"
#include "Game/IW3/GameIW3.h"
#include "Game/IW3/IW3.h"
#include "Game/IW3/ZoneConstantsIW3.h"
#include "Utils/ClassUtils.h"
#include "Writing/Processor/OutputProcessorDeflate.h"
#include "Writing/Steps/StepAddOutputProcessor.h"
#include "Writing/Steps/StepWriteXBlockSizes.h"
#include "Writing/Steps/StepWriteZoneContentToFile.h"
#include "Writing/Steps/StepWriteZoneContentToMemory.h"
#include "Writing/Steps/StepWriteZoneHeader.h"
#include "Writing/Steps/StepWriteZoneSizes.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

using namespace IW3;

namespace
{
    void SetupBlocks(ZoneWriter& writer)
    {
#define XBLOCK_DEF(name, type) std::make_unique<XBlock>(STR(name), name, type)

        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_TEMP, XBlockType::BLOCK_TYPE_TEMP));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_RUNTIME, XBlockType::BLOCK_TYPE_RUNTIME));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_LARGE_RUNTIME, XBlockType::BLOCK_TYPE_RUNTIME));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_PHYSICAL_RUNTIME, XBlockType::BLOCK_TYPE_RUNTIME));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_VIRTUAL, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_LARGE, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_PHYSICAL, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_VERTEX, XBlockType::BLOCK_TYPE_NORMAL));
        writer.AddXBlock(XBLOCK_DEF(IW3::XFILE_BLOCK_INDEX, XBlockType::BLOCK_TYPE_NORMAL));

#undef XBLOCK_DEF
    }

    uint32_t ImageCardMemory(const GfxImageLoadDef& loadDef)
    {
        constexpr auto IMG_FLAG_NOMIPMAPS = 1 << 1;
        constexpr auto IMG_FLAG_CUBEMAP = 1 << 2;

        const auto levelSize = [&loadDef](const uint32_t width, const uint32_t height, const uint32_t depth) -> uint32_t
        {
            const auto blocks = ((width + 3u) >> 2u) * ((height + 3u) >> 2u) * depth;
            switch (static_cast<uint32_t>(loadDef.format))
            {
            case 21u:
            case 22u:
            case 75u:
            case 112u:
            case 114u:
                return 4u * width * height * depth;
            case 51u:
            case 80u:
                return 2u * width * height * depth;
            case 28u:
            case 50u:
                return width * height * depth;
            case 0x31545844u:
                return 8u * blocks;
            case 0x33545844u:
            case 0x35545844u:
                return 16u * blocks;
            default:
                return 0u;
            }
        };

        uint32_t width = loadDef.dimensions[0];
        uint32_t height = loadDef.dimensions[1];
        uint32_t depth = loadDef.dimensions[2];
        auto size = levelSize(width, height, depth);
        if ((loadDef.flags & IMG_FLAG_NOMIPMAPS) == 0 && width + height + depth > 3u)
        {
            do
            {
                width = std::max(width >> 1u, 1u);
                height = std::max(height >> 1u, 1u);
                depth = std::max(depth >> 1u, 1u);
                size += levelSize(width, height, depth);
            } while (width + height + depth > 3u);
        }

        if ((loadDef.flags & IMG_FLAG_CUBEMAP) != 0)
            size *= 6u;

        return size;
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
            if (loadDef && loadDef->resourceSize == 0u && image->category != IMG_CATEGORY_WATER)
                size += ImageCardMemory(*loadDef);
        }

        return size;
    }

    ZoneHeader CreateHeaderForParams()
    {
        ZoneHeader header{};
        header.m_version = ZoneConstants::ZONE_VERSION_PC;
        memcpy(header.m_magic, ZoneConstants::MAGIC_UNSIGNED, sizeof(ZoneHeader::m_magic));

        return header;
    }
} // namespace

std::unique_ptr<ZoneWriter> ZoneWriterFactory::CreateWriter(const Zone& zone) const
{
    auto writer = std::make_unique<ZoneWriter>();

    SetupBlocks(*writer);

    auto contentInMemory = std::make_unique<StepWriteZoneContentToMemory>(
        std::make_unique<ContentWriter>(zone), zone, 32u, ZoneConstants::OFFSET_BLOCK_BIT_COUNT, ZoneConstants::OFFSET_BIT_COUNT, ZoneConstants::INSERT_BLOCK);
    auto* contentInMemoryPtr = contentInMemory.get();
    writer->AddWritingStep(std::move(contentInMemory));

    // Write zone header
    writer->AddWritingStep(std::make_unique<StepWriteZoneHeader>(CreateHeaderForParams()));

    writer->AddWritingStep(std::make_unique<StepAddOutputProcessor>(std::make_unique<OutputProcessorDeflate>(OutputProcessorDeflate::DEFAULT_BUFFER_SIZE, 9)));

    // Start of the XFile struct
    writer->AddWritingStep(std::make_unique<StepWriteZoneSizes>(contentInMemoryPtr,
                                                                [&zone]
                                                                {
                                                                    return ExternalSize(zone);
                                                                }));
    writer->AddWritingStep(std::make_unique<StepWriteXBlockSizes>(zone));

    // Start of the zone content
    writer->AddWritingStep(std::make_unique<StepWriteZoneContentToFile>(contentInMemoryPtr));

    return std::move(writer);
}
