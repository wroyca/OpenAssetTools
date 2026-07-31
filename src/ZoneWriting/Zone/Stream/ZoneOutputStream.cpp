#include "ZoneOutputStream.h"

#include "InMemoryZoneData.h"
#include "Utils/Alignment.h"
#include "Zone/XBlock.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <map>
#include <optional>
#include <stack>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace
{
    class ReusableEntry
    {
    public:
        ReusableEntry(void* startPtr, const size_t entrySize, const size_t entryCount, const size_t blockSize, const uintptr_t startZonePtr)
            : m_start_ptr(startPtr),
              m_end_ptr(reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(startPtr) + entrySize * entryCount)),
              m_start_zone_ptr(startZonePtr),
              m_entry_size(entrySize),
              m_entry_count(entryCount),
              m_block_size(blockSize)
        {
        }

        void* m_start_ptr;
        void* m_end_ptr;
        uintptr_t m_start_zone_ptr;
        size_t m_entry_size;
        size_t m_entry_count;
        size_t m_block_size;
    };

    class InMemoryZoneOutputStream final : public ZoneOutputStream
    {
    public:
        InMemoryZoneOutputStream(const unsigned pointerBitCount,
                                 const unsigned blockBitCount,
                                 const unsigned offsetBitCount,
                                 std::vector<XBlock*>& blocks,
                                 const block_t insertBlock,
                                 InMemoryZoneData& zoneData)
            : m_zone_data(zoneData),
              m_blocks(blocks),
              m_block_bit_count(blockBitCount),
              m_offset_bit_count(offsetBitCount),
              m_pointer_byte_count(pointerBitCount / 8u),

              // -1
              m_zone_ptr_following(std::numeric_limits<std::uintptr_t>::max() >> ((sizeof(std::uintptr_t) * 8u) - pointerBitCount)),

              // -2
              m_zone_ptr_insert((std::numeric_limits<std::uintptr_t>::max() >> ((sizeof(std::uintptr_t) * 8u) - pointerBitCount)) - 1u)
        {
            assert(pointerBitCount % 8u == 0u);
            assert(offsetBitCount + blockBitCount <= pointerBitCount);
            assert(insertBlock < static_cast<block_t>(blocks.size()));

            m_insert_block = blocks[insertBlock];
        }

        [[nodiscard]] unsigned GetPointerByteCount() const override
        {
            return m_pointer_byte_count;
        }

        void PushBlock(const block_t block) override
        {
            assert(block < static_cast<block_t>(m_blocks.size()));

            auto* newBlock = m_blocks[block];

            assert(newBlock->m_index == block);

            m_block_stack.push(newBlock);

            if (newBlock->m_type == XBlockType::BLOCK_TYPE_TEMP)
            {
                if (m_temp_sizes.empty())
                    m_temp_sizes.push(0);
                else
                    m_temp_sizes.push(m_temp_sizes.top());
            }
        }

        block_t PopBlock() override
        {
            assert(!m_block_stack.empty());

            if (m_block_stack.empty())
                return -1;

            auto* poppedBlock = m_block_stack.top();
            m_block_stack.pop();

            // If temp block is popped, see if its size is bigger than the current maximum temp size
            if (poppedBlock->m_type == XBlockType::BLOCK_TYPE_TEMP)
            {
                const auto tempSize = m_temp_sizes.top();
                m_temp_sizes.pop();

                poppedBlock->m_buffer_size = std::max(tempSize, poppedBlock->m_buffer_size);
            }

            return poppedBlock->m_index;
        }

        void Align(const unsigned align) override
        {
            assert(!m_block_stack.empty());

            if (align > 1)
            {
                auto* block = m_block_stack.top();

                if (block->m_type == XBlockType::BLOCK_TYPE_TEMP)
                    m_temp_sizes.top() = utils::Align(m_temp_sizes.top(), static_cast<size_t>(align));
                else
                    block->m_buffer_size = utils::Align(block->m_buffer_size, static_cast<size_t>(align));
            }
        }

        ZoneOutputOffset WriteDataRaw(const void* src, const size_t size) override
        {
            auto* result = m_zone_data.GetBufferOfSize(size);
            memcpy(result, src, size);

            return ZoneOutputOffset(result);
        }

        ZoneOutputOffset WriteDataInBlock(const void* src, const size_t size) override
        {
            assert(!m_block_stack.empty());

            if (m_block_stack.empty())
                return ZoneOutputOffset();

            const auto* block = m_block_stack.top();

            void* result = nullptr;
            switch (block->m_type)
            {
            case XBlockType::BLOCK_TYPE_TEMP:
            case XBlockType::BLOCK_TYPE_NORMAL:
                result = m_zone_data.GetBufferOfSize(size);
                memcpy(result, src, size);
                RecordWrittenRegion(result, size, *block);
                break;

            case XBlockType::BLOCK_TYPE_RUNTIME:
                break;

            case XBlockType::BLOCK_TYPE_DELAY:
                assert(false);
                break;
            }

            IncBlockPos(size);

            return ZoneOutputOffset(result);
        }

        void IncBlockPos(const size_t size) override
        {
            assert(!m_block_stack.empty());

            if (m_block_stack.empty())
                return;

            auto* block = m_block_stack.top();
            if (block->m_type == XBlockType::BLOCK_TYPE_TEMP)
            {
                m_temp_sizes.top() += size;
            }
            else
            {
                block->m_buffer_size += size;
            }
        }

        void WriteNullTerminated(const void* src) override
        {
            const auto len = strlen(static_cast<const char*>(src));
            WriteDataInBlock(src, len + 1);
        }

        ZoneStreamFillWriteAccessor WriteWithFill(const size_t size) override
        {
            // If no block has been pushed, load raw
            if (!m_block_stack.empty())
            {
                const auto* block = m_block_stack.top();

                void* result = nullptr;
                switch (block->m_type)
                {
                case XBlockType::BLOCK_TYPE_TEMP:
                case XBlockType::BLOCK_TYPE_NORMAL:
                    result = m_zone_data.GetBufferOfSize(size);
                    RecordWrittenRegion(result, size, *block);
                    break;

                case XBlockType::BLOCK_TYPE_RUNTIME:
                case XBlockType::BLOCK_TYPE_DELAY:
                    assert(false);
                    break;
                }

                IncBlockPos(size);

                return ZoneStreamFillWriteAccessor(result, size);
            }

            return ZoneStreamFillWriteAccessor(m_zone_data.GetBufferOfSize(size), size);
        }

        void MarkFollowing(const ZoneOutputOffset outputOffset) override
        {
            assert(!m_block_stack.empty());

            auto* ptr = static_cast<char*>(outputOffset.Offset());
            assert(ptr != nullptr);

            if (m_block_stack.top()->m_type == XBlockType::BLOCK_TYPE_TEMP && !NormalBlockZonePointer(ptr))
            {
                for (auto i = 0u; i < m_pointer_byte_count; i++)
                    ptr[i] = reinterpret_cast<const char*>(&m_zone_ptr_insert)[i];
            }
            else
            {
                for (auto i = 0u; i < m_pointer_byte_count; i++)
                    ptr[i] = reinterpret_cast<const char*>(&m_zone_ptr_following)[i];
            }
        }

        bool ReusableShouldWrite(void* ptr, const ZoneOutputOffset outputOffset, const size_t entrySize, const std::type_index type) override
        {
            assert(!m_block_stack.empty());

            m_pending_pointer_location = outputOffset.Offset();

            if (ptr == nullptr)
                return false;

            const auto foundEntriesForType = m_reusable_entries.find(type);
            if (foundEntriesForType == m_reusable_entries.end())
            {
                return true;
            }

            const auto* containingEntry = FindContainingEntry(type, foundEntriesForType->second, ptr);
            if (containingEntry)
            {
                const auto& entry = *containingEntry;
                {
                    assert((reinterpret_cast<uintptr_t>(ptr) - reinterpret_cast<uintptr_t>(entry.m_start_ptr)) % entrySize == 0);

                    const auto entryIndex = (reinterpret_cast<uintptr_t>(ptr) - reinterpret_cast<uintptr_t>(entry.m_start_ptr)) / entry.m_entry_size;
                    const auto finalZonePointer = entry.m_start_zone_ptr + entryIndex * entry.m_block_size;
                    auto* writtenPtrOffset = outputOffset.Offset();

                    for (auto i = 0u; i < m_pointer_byte_count; i++)
                        static_cast<char*>(writtenPtrOffset)[i] = reinterpret_cast<const char*>(&finalZonePointer)[i];

                    return false;
                }
            }

            if (m_past_end_arrays.empty())
                return true;

            for (const auto& entry : foundEntriesForType->second)
            {
                if (ptr != entry.m_end_ptr)
                    continue;

                const auto pastEndArray = m_past_end_arrays.find(entry.m_start_ptr);
                if (pastEndArray != m_past_end_arrays.end())
                {
                    const auto entryCount = (reinterpret_cast<uintptr_t>(ptr) - reinterpret_cast<uintptr_t>(entry.m_start_ptr)) / entry.m_entry_size;
                    auto finalZonePointer = entry.m_start_zone_ptr + entryCount * entry.m_block_size;
                    if (const auto* following = FindEntryOfAnyType(pastEndArray->second))
                        finalZonePointer = following->m_start_zone_ptr;

                    auto* writtenPtrOffset = outputOffset.Offset();

                    for (auto i = 0u; i < m_pointer_byte_count; i++)
                        static_cast<char*>(writtenPtrOffset)[i] = reinterpret_cast<const char*>(&finalZonePointer)[i];

                    return false;
                }
            }

            return true;
        }

        void ReusableAddOffset(void* ptr, const size_t size, const size_t count, const size_t blockSize, std::type_index type) override
        {
            assert(!m_block_stack.empty());

            const auto inTemp = m_block_stack.top()->m_type == XBlockType::BLOCK_TYPE_TEMP;
            uintptr_t zoneOffset;
            if (!inTemp)
                zoneOffset = GetCurrentZonePointer();
            else if (const auto pointerLocation = NormalBlockZonePointer(m_pending_pointer_location))
                zoneOffset = *pointerLocation;
            else
                zoneOffset = InsertPointer();
            auto& entries = m_reusable_entries[type];
            entries.emplace_back(ptr, size, count, blockSize, zoneOffset);
            IndexEntry(type, entries.back(), entries.size() - 1u);
        }

        void IndexEntry(const std::type_index type, const ReusableEntry& entry, const size_t entryIndex)
        {
            auto& index = m_reusable_index[type];
            if (index.m_overlapping)
                return;

            const auto next = index.m_by_start.lower_bound(entry.m_start_ptr);
            const auto& entries = m_reusable_entries[type];
            if (next != index.m_by_start.end() && (next->first == entry.m_start_ptr || next->first < entry.m_end_ptr))
            {
                index.m_overlapping = true;
                return;
            }

            if (next != index.m_by_start.begin() && entries[std::prev(next)->second].m_end_ptr > entry.m_start_ptr)
            {
                index.m_overlapping = true;
                return;
            }

            index.m_by_start.emplace_hint(next, entry.m_start_ptr, entryIndex);
        }

        [[nodiscard]] const ReusableEntry* FindContainingEntry(const std::type_index type, const std::vector<ReusableEntry>& entries, const void* ptr) const
        {
            const auto foundIndex = m_reusable_index.find(type);
            if (foundIndex == m_reusable_index.end() || foundIndex->second.m_overlapping)
            {
                for (const auto& entry : entries)
                {
                    if (ptr >= entry.m_start_ptr && ptr < entry.m_end_ptr)
                        return &entry;
                }

                return nullptr;
            }

            const auto& byStart = foundIndex->second.m_by_start;
            auto next = byStart.upper_bound(ptr);
            if (next == byStart.begin())
                return nullptr;

            const auto& entry = entries[std::prev(next)->second];
            return ptr < entry.m_end_ptr ? &entry : nullptr;
        }

        void ShareStringsByValue() override
        {
            m_share_strings_by_value = true;
        }

        void AllowPointerPastEnd(const void* arrayStart, const void* followingArrayStart) override
        {
            m_past_end_arrays.emplace(arrayStart, followingArrayStart);
        }

        [[nodiscard]] const ReusableEntry* FindEntryOfAnyType(const void* startPtr) const
        {
            if (!startPtr)
                return nullptr;

            for (const auto& [type, entries] : m_reusable_entries)
            {
                for (const auto& entry : entries)
                {
                    if (entry.m_start_ptr == startPtr)
                        return &entry;
                }
            }

            return nullptr;
        }

        bool ReusableShouldWriteString(const char* str, const ZoneOutputOffset outputOffset) override
        {
            if (!ZoneOutputStream::ReusableShouldWrite(str, outputOffset))
                return false;

            if (!m_share_strings_by_value)
                return true;

            const auto existing = m_strings_by_value.find(str);
            if (existing == m_strings_by_value.end())
                return true;

            auto* writtenPtrOffset = static_cast<char*>(outputOffset.Offset());
            for (auto i = 0u; i < m_pointer_byte_count; i++)
                writtenPtrOffset[i] = reinterpret_cast<const char*>(&existing->second)[i];

            return false;
        }

        void ReusableAddStringOffset(const char* str) override
        {
            ZoneOutputStream::ReusableAddOffset(str);

            if (m_share_strings_by_value)
                m_strings_by_value.emplace(str, m_reusable_entries[std::type_index(typeid(const char))].back().m_start_zone_ptr);
        }

        uintptr_t GetCurrentZonePointer()
        {
            assert(!m_block_stack.empty());
            assert(m_block_stack.top()->m_type == XBlockType::BLOCK_TYPE_NORMAL);

            uintptr_t ptr = 0;
            ptr |= static_cast<uintptr_t>(m_block_stack.top()->m_index) << m_offset_bit_count;
            ptr |= m_block_stack.top()->m_buffer_size & (UINTPTR_MAX >> (sizeof(uintptr_t) * 8u - m_offset_bit_count));
            ptr++;

            return ptr;
        }

        void RecordWrittenRegion(const void* buffer, const size_t size, const XBlock& block)
        {
            if (size == 0)
                return;

            const auto start = reinterpret_cast<uintptr_t>(buffer);
            const auto blockOffset = block.m_type == XBlockType::BLOCK_TYPE_TEMP ? m_temp_sizes.top() : block.m_buffer_size;

            if (!m_written_regions.empty())
            {
                auto& [lastStart, last] = *m_written_regions.rbegin();
                if (lastStart + last.m_size == start && last.m_block == &block && last.m_block_offset + last.m_size == blockOffset)
                {
                    last.m_size += size;
                    return;
                }
            }

            m_written_regions.insert_or_assign(start, WrittenRegion{size, &block, blockOffset});
        }

        [[nodiscard]] std::optional<uintptr_t> NormalBlockZonePointer(const void* location) const
        {
            const auto address = reinterpret_cast<uintptr_t>(location);
            auto region = m_written_regions.upper_bound(address);
            if (region == m_written_regions.begin())
                return std::nullopt;

            --region;
            const auto& [start, written] = *region;
            if (address >= start + written.m_size || written.m_block->m_type != XBlockType::BLOCK_TYPE_NORMAL)
                return std::nullopt;

            uintptr_t ptr = 0;
            ptr |= static_cast<uintptr_t>(written.m_block->m_index) << m_offset_bit_count;
            ptr |= (written.m_block_offset + (address - start)) & (UINTPTR_MAX >> (sizeof(uintptr_t) * 8u - m_offset_bit_count));
            ptr++;

            return ptr;
        }

        uintptr_t InsertPointer()
        {
            PushBlock(m_insert_block->m_index);

            Align(m_pointer_byte_count);
            const auto result = GetCurrentZonePointer();
            IncBlockPos(m_pointer_byte_count);

            PopBlock();

            return result;
        }

        InMemoryZoneData& m_zone_data;
        std::vector<XBlock*>& m_blocks;

        std::stack<XBlock*> m_block_stack;
        std::stack<size_t> m_temp_sizes;

        unsigned m_block_bit_count;
        unsigned m_offset_bit_count;
        unsigned m_pointer_byte_count;
        XBlock* m_insert_block;

        uintptr_t m_zone_ptr_following;
        uintptr_t m_zone_ptr_insert;

        bool m_share_strings_by_value = false;
        std::unordered_map<std::string, uintptr_t> m_strings_by_value;

        struct WrittenRegion
        {
            size_t m_size;
            const XBlock* m_block;
            size_t m_block_offset;
        };

        std::map<uintptr_t, WrittenRegion> m_written_regions;
        void* m_pending_pointer_location = nullptr;

        std::unordered_map<std::type_index, std::vector<ReusableEntry>> m_reusable_entries;

        struct ReusableIndex
        {
            std::map<const void*, size_t> m_by_start;
            bool m_overlapping = false;
        };

        std::unordered_map<std::type_index, ReusableIndex> m_reusable_index;
        std::unordered_map<const void*, const void*> m_past_end_arrays;
    };
} // namespace

ZoneOutputOffset::ZoneOutputOffset()
    : m_offset(nullptr)
{
}

ZoneOutputOffset::ZoneOutputOffset(void* offset)
    : m_offset(offset)
{
}

ZoneOutputOffset ZoneOutputOffset::AtOffset(const size_t innerOffset) const
{
    return ZoneOutputOffset(static_cast<char*>(m_offset) + innerOffset);
}

void ZoneOutputOffset::Inc(const size_t size)
{
    m_offset = static_cast<void*>(static_cast<char*>(m_offset) + size);
}

void* ZoneOutputOffset::Offset() const
{
    return m_offset;
}

std::unique_ptr<ZoneOutputStream> ZoneOutputStream::Create(
    unsigned pointerBitCount, unsigned blockBitCount, unsigned offsetBitCount, std::vector<XBlock*>& blocks, block_t insertBlock, InMemoryZoneData& zoneData)
{
    return std::make_unique<InMemoryZoneOutputStream>(pointerBitCount, blockBitCount, offsetBitCount, blocks, insertBlock, zoneData);
}

ZoneStreamFillWriteAccessor::ZoneStreamFillWriteAccessor(void* blockBuffer, const size_t bufferSize)
    : m_block_buffer(blockBuffer),
      m_buffer_size(bufferSize)
{
}

ZoneStreamFillWriteAccessor ZoneStreamFillWriteAccessor::AtOffset(const size_t offset) const
{
    assert(m_block_buffer);
    return ZoneStreamFillWriteAccessor(static_cast<char*>(m_block_buffer) + offset, m_buffer_size - offset);
}

ZoneOutputOffset ZoneStreamFillWriteAccessor::Offset() const
{
    assert(m_block_buffer);
    return ZoneOutputOffset(m_block_buffer);
}
