#include "LoaderStructuredDataDefIW5.h"

#include "Game/IW5/IW5.h"
#include "StructuredDataDef/StructuredDataDefReader.h"
#include "Utils/Alignment.h"

#include <algorithm>
#include <cassert>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace IW5;

namespace
{
    class StructuredDataDefLoader final : public AssetCreator<AssetStructuredDataDef>
    {
    public:
        StructuredDataDefLoader(MemoryManager& memory, ISearchPath& searchPath)
            : m_memory(memory),
              m_search_path(searchPath)
        {
        }

        AssetCreationResult CreateAsset(const std::string& assetName, AssetCreationContext& context) override
        {
            const auto file = m_search_path.Open(assetName);
            if (!file.IsOpen())
                return AssetCreationResult::NoAction();

            StructuredDataDefReader reader(*file.m_stream, assetName, m_search_path);

            bool readingDefsSuccessful;
            const auto defs = reader.ReadStructureDataDefs(readingDefsSuccessful);

            if (!readingDefsSuccessful)
                return AssetCreationResult::Failure();

            m_residue.clear();
            m_residue_offset = 0uz;
            if (const auto residueFile = m_search_path.Open(assetName + ".residue"); residueFile.IsOpen())
            {
                uint32_t value;
                while (residueFile.m_stream->read(reinterpret_cast<char*>(&value), sizeof(value)))
                    m_residue.emplace_back(value);
            }

            return AssetCreationResult::Success(context.AddAsset<AssetStructuredDataDef>(assetName, ConvertSet(assetName, defs)));
        }

    private:
        struct UnsetTypeValues
        {
            std::vector<std::unordered_map<std::string, unsigned>> m_properties;
            std::unordered_map<size_t, unsigned> m_indexed_arrays;
            std::unordered_map<size_t, unsigned> m_enumed_arrays;
        };

        static bool IsUnsetCategory(const CommonStructuredDataTypeCategory category)
        {
            return category != CommonStructuredDataTypeCategory::ENUM && category != CommonStructuredDataTypeCategory::STRUCT
                   && category != CommonStructuredDataTypeCategory::STRING && category != CommonStructuredDataTypeCategory::INDEXED_ARRAY
                   && category != CommonStructuredDataTypeCategory::ENUM_ARRAY;
        }

        UnsetTypeValues ReadUnsetTypeValues(const CommonStructuredDataDef& def)
        {
            UnsetTypeValues result;
            result.m_properties.resize(def.m_structs.size());

            if (m_residue_offset >= m_residue.size())
                return result;

            const auto valueCount = m_residue[m_residue_offset++];
            const auto valuesEnd = std::min(m_residue_offset + valueCount, m_residue.size());

            for (auto structIndex = 0uz; structIndex < def.m_structs.size(); structIndex++)
            {
                for (const auto& property : def.m_structs[structIndex]->m_properties)
                {
                    auto type = property.m_type;
                    std::optional<CommonStructuredDataType> innermostArray;
                    while (type.m_category == CommonStructuredDataTypeCategory::INDEXED_ARRAY
                           || type.m_category == CommonStructuredDataTypeCategory::ENUM_ARRAY)
                    {
                        innermostArray = type;
                        if (type.m_category == CommonStructuredDataTypeCategory::INDEXED_ARRAY)
                            type = def.m_indexed_arrays[type.m_info.type_index].m_array_type;
                        else
                            type = def.m_enumed_arrays[type.m_info.type_index].m_array_type;
                    }

                    if (!IsUnsetCategory(type.m_category) || m_residue_offset >= valuesEnd)
                        continue;

                    const auto value = m_residue[m_residue_offset++];
                    if (!innermostArray)
                        result.m_properties[structIndex].emplace(property.m_name, value);
                    else if (innermostArray->m_category == CommonStructuredDataTypeCategory::INDEXED_ARRAY)
                        result.m_indexed_arrays.emplace(innermostArray->m_info.type_index, value);
                    else
                        result.m_enumed_arrays.emplace(innermostArray->m_info.type_index, value);
                }
            }

            m_residue_offset = valuesEnd;
            return result;
        }

        static StructuredDataType ConvertType(const CommonStructuredDataType inputType, const std::optional<unsigned> unsetValue)
        {
            auto result = ConvertType(inputType);
            if (unsetValue && IsUnsetCategory(inputType.m_category))
            {
                result.u.stringDataLength = *unsetValue;
            }

            return result;
        }

        static StructuredDataType ConvertType(const CommonStructuredDataType inputType)
        {
            switch (inputType.m_category)
            {
            case CommonStructuredDataTypeCategory::INT:
                return {.type = DATA_INT, .u = {}};
            case CommonStructuredDataTypeCategory::BYTE:
                return {.type = DATA_BYTE, .u = {}};
            case CommonStructuredDataTypeCategory::BOOL:
                return {.type = DATA_BOOL, .u = {}};
            case CommonStructuredDataTypeCategory::FLOAT:
                return {.type = DATA_FLOAT, .u = {}};
            case CommonStructuredDataTypeCategory::SHORT:
                return {.type = DATA_SHORT, .u = {}};
            case CommonStructuredDataTypeCategory::STRING:
                return {.type = DATA_STRING, .u = {static_cast<unsigned>(inputType.m_info.string_length)}};
            case CommonStructuredDataTypeCategory::ENUM:
                return {.type = DATA_ENUM, .u = {static_cast<unsigned>(inputType.m_info.type_index)}};
            case CommonStructuredDataTypeCategory::STRUCT:
                return {.type = DATA_STRUCT, .u = {static_cast<unsigned>(inputType.m_info.type_index)}};
            case CommonStructuredDataTypeCategory::INDEXED_ARRAY:
                return {.type = DATA_INDEXED_ARRAY, .u = {static_cast<unsigned>(inputType.m_info.type_index)}};
            case CommonStructuredDataTypeCategory::ENUM_ARRAY:
                return {.type = DATA_ENUM_ARRAY, .u = {static_cast<unsigned>(inputType.m_info.type_index)}};
            case CommonStructuredDataTypeCategory::UNKNOWN:
            default:
                assert(false);
                return {.type = DATA_INT, .u = {0}};
            }
        }

        void ConvertEnum(CommonStructuredDataEnum& inputEnum, StructuredDataEnum& outputEnum) const
        {
            outputEnum.entryCount = static_cast<int>(inputEnum.m_entries.size());
            if (inputEnum.m_reserved_entry_count <= 0)
                outputEnum.reservedEntryCount = outputEnum.entryCount;
            else
                outputEnum.reservedEntryCount = inputEnum.m_reserved_entry_count;

            inputEnum.SortEntriesByName();
            if (!inputEnum.m_entries.empty())
            {
                outputEnum.entries = m_memory.Alloc<StructuredDataEnumEntry>(inputEnum.m_entries.size());
                for (auto entryIndex = 0u; entryIndex < inputEnum.m_entries.size(); entryIndex++)
                {
                    auto& outputEntry = outputEnum.entries[entryIndex];
                    const auto& inputEntry = inputEnum.m_entries[entryIndex];

                    outputEntry.string = m_memory.Dup(inputEntry.m_name.c_str());
                    outputEntry.index = static_cast<uint16_t>(inputEntry.m_value);
                }
            }
            else
                outputEnum.entries = m_memory.Alloc<StructuredDataEnumEntry>(1);
        }

        void ConvertStruct(CommonStructuredDataStruct& inputStruct,
                           StructuredDataStruct& outputStruct,
                           const bool isRoot,
                           const std::unordered_map<std::string, unsigned>& unsetValues) const
        {
            outputStruct.size = static_cast<int>(inputStruct.m_size_in_byte);
            outputStruct.bitOffset = 0u;
            for (const auto& property : inputStruct.m_properties)
            {
                if (property.m_type.m_category == CommonStructuredDataTypeCategory::BOOL)
                    outputStruct.bitOffset = static_cast<unsigned>(property.m_offset_in_bits + 1u - (isRoot ? 64u : 0u));
            }

            outputStruct.propertyCount = static_cast<int>(inputStruct.m_properties.size());
            inputStruct.SortPropertiesByName();
            if (!inputStruct.m_properties.empty())
            {
                outputStruct.properties = m_memory.Alloc<StructuredDataStructProperty>(inputStruct.m_properties.size());
                for (auto propertyIndex = 0u; propertyIndex < inputStruct.m_properties.size(); propertyIndex++)
                {
                    auto& outputProperty = outputStruct.properties[propertyIndex];
                    const auto& inputProperty = inputStruct.m_properties[propertyIndex];

                    outputProperty.name = m_memory.Dup(inputProperty.m_name.c_str());
                    outputProperty.validation = static_cast<StructuredDataValidationType>(inputProperty.m_validation);
                    const auto unsetValue = unsetValues.find(inputProperty.m_name);
                    outputProperty.type = ConvertType(inputProperty.m_type, unsetValue != unsetValues.end() ? std::optional(unsetValue->second) : std::nullopt);

                    if (outputProperty.type.type != DATA_BOOL)
                    {
                        assert(inputProperty.m_offset_in_bits % 8 == 0);
                        outputProperty.offset = static_cast<unsigned>(inputProperty.m_offset_in_bits / 8uz);
                    }
                    else
                        outputProperty.offset = static_cast<unsigned>(inputProperty.m_offset_in_bits);
                }
            }
            else
                outputStruct.properties = m_memory.Alloc<StructuredDataStructProperty>(1);
        }

        static void ConvertIndexedArray(const CommonStructuredDataIndexedArray& inputIndexedArray,
                                        StructuredDataIndexedArray& outputIndexedArray,
                                        const std::optional<unsigned> unsetValue)
        {
            outputIndexedArray.arraySize = static_cast<int>(inputIndexedArray.m_element_count);
            outputIndexedArray.elementType = ConvertType(inputIndexedArray.m_array_type, unsetValue);
            outputIndexedArray.elementSize = static_cast<unsigned>(utils::Align(inputIndexedArray.m_element_size_in_bits, 8uz) / 8uz);
        }

        static void ConvertEnumedArray(const CommonStructuredDataEnumedArray& inputEnumedArray,
                                       StructuredDataEnumedArray& outputEnumedArray,
                                       const std::optional<unsigned> unsetValue)
        {
            outputEnumedArray.enumIndex = static_cast<int>(inputEnumedArray.m_enum_index);
            outputEnumedArray.elementType = ConvertType(inputEnumedArray.m_array_type, unsetValue);
            outputEnumedArray.elementSize = static_cast<unsigned>(utils::Align(inputEnumedArray.m_element_size_in_bits, 8uz) / 8uz);
        }

        void ConvertDef(const CommonStructuredDataDef& inputDef, StructuredDataDef& outputDef)
        {
            const auto unsetValues = ReadUnsetTypeValues(inputDef);

            const auto findUnsetValue = [](const std::unordered_map<size_t, unsigned>& values, const size_t index) -> std::optional<unsigned>
            {
                const auto value = values.find(index);
                if (value == values.end())
                    return std::nullopt;

                return value->second;
            };

            outputDef.version = inputDef.m_version;
            outputDef.formatChecksum = static_cast<unsigned>(inputDef.m_checksum);

            outputDef.enumCount = static_cast<int>(inputDef.m_enums.size());
            if (!inputDef.m_enums.empty())
            {
                outputDef.enums = m_memory.Alloc<StructuredDataEnum>(inputDef.m_enums.size());
                for (auto enumIndex = 0u; enumIndex < inputDef.m_enums.size(); enumIndex++)
                    ConvertEnum(*inputDef.m_enums[enumIndex], outputDef.enums[enumIndex]);
            }
            else
                outputDef.enums = m_memory.Alloc<StructuredDataEnum>(1);

            outputDef.structCount = static_cast<int>(inputDef.m_structs.size());
            if (!inputDef.m_structs.empty())
            {
                outputDef.structs = m_memory.Alloc<StructuredDataStruct>(inputDef.m_structs.size());
                for (auto structIndex = 0u; structIndex < inputDef.m_structs.size(); structIndex++)
                    ConvertStruct(*inputDef.m_structs[structIndex],
                                  outputDef.structs[structIndex],
                                  inputDef.m_root_type.m_category == CommonStructuredDataTypeCategory::STRUCT
                                      && inputDef.m_root_type.m_info.type_index == structIndex,
                                  unsetValues.m_properties[structIndex]);
            }
            else
                outputDef.structs = m_memory.Alloc<StructuredDataStruct>(1);

            outputDef.indexedArrayCount = static_cast<int>(inputDef.m_indexed_arrays.size());
            if (!inputDef.m_indexed_arrays.empty())
            {
                outputDef.indexedArrays = m_memory.Alloc<StructuredDataIndexedArray>(inputDef.m_indexed_arrays.size());
                for (auto indexedArrayIndex = 0u; indexedArrayIndex < inputDef.m_indexed_arrays.size(); indexedArrayIndex++)
                    ConvertIndexedArray(inputDef.m_indexed_arrays[indexedArrayIndex],
                                        outputDef.indexedArrays[indexedArrayIndex],
                                        findUnsetValue(unsetValues.m_indexed_arrays, indexedArrayIndex));
            }
            else
                outputDef.indexedArrays = m_memory.Alloc<StructuredDataIndexedArray>(1);

            outputDef.enumedArrayCount = static_cast<int>(inputDef.m_enumed_arrays.size());
            if (!inputDef.m_enumed_arrays.empty())
            {
                outputDef.enumedArrays = m_memory.Alloc<StructuredDataEnumedArray>(inputDef.m_enumed_arrays.size());
                for (auto enumedArrayIndex = 0u; enumedArrayIndex < inputDef.m_enumed_arrays.size(); enumedArrayIndex++)
                    ConvertEnumedArray(inputDef.m_enumed_arrays[enumedArrayIndex],
                                       outputDef.enumedArrays[enumedArrayIndex],
                                       findUnsetValue(unsetValues.m_enumed_arrays, enumedArrayIndex));
            }
            else
                outputDef.enumedArrays = m_memory.Alloc<StructuredDataEnumedArray>(1);

            outputDef.rootType = ConvertType(inputDef.m_root_type);
            outputDef.size = static_cast<unsigned>(inputDef.m_size_in_byte);
        }

        static void RestoreStructIndices(CommonStructuredDataDef& def)
        {
            const auto count = def.m_structs.size();
            std::vector<size_t> target(count, count);
            std::vector<bool> used(count, false);
            auto rootIndex = count;
            for (auto i = 0uz; i < count; i++)
            {
                const auto& name = def.m_structs[i]->m_name;
                if (name == "root")
                {
                    rootIndex = i;
                    continue;
                }

                constexpr std::string_view prefix = "STRUCT_";
                if (!name.starts_with(prefix))
                    return;

                auto index = 0uz;
                const auto* end = name.data() + name.size();
                const auto [last, error] = std::from_chars(name.data() + prefix.size(), end, index);
                if (error != std::errc() || last != end || index >= count || used[index])
                    return;

                target[i] = index;
                used[index] = true;
            }

            if (rootIndex < count)
            {
                const auto free = std::ranges::find(used, false);
                if (free == used.end())
                    return;

                target[rootIndex] = static_cast<size_t>(free - used.begin());
            }

            if (std::ranges::find(target, count) != target.end())
                return;

            const auto remap = [&target](CommonStructuredDataType& type)
            {
                if (type.m_category == CommonStructuredDataTypeCategory::STRUCT)
                    type.m_info.type_index = target[type.m_info.type_index];
            };

            for (const auto& _struct : def.m_structs)
            {
                for (auto& property : _struct->m_properties)
                    remap(property.m_type);
            }
            for (auto& indexedArray : def.m_indexed_arrays)
                remap(indexedArray.m_array_type);
            for (auto& enumedArray : def.m_enumed_arrays)
                remap(enumedArray.m_array_type);
            remap(def.m_root_type);

            std::vector<std::unique_ptr<CommonStructuredDataStruct>> structs(count);
            for (auto i = 0uz; i < count; i++)
                structs[target[i]] = std::move(def.m_structs[i]);
            def.m_structs = std::move(structs);
        }

        StructuredDataDefSet* ConvertSet(const std::string& assetName, const std::vector<std::unique_ptr<CommonStructuredDataDef>>& commonDefs)
        {
            auto* set = m_memory.Alloc<StructuredDataDefSet>();
            set->name = m_memory.Dup(assetName.c_str());

            set->defCount = static_cast<unsigned>(commonDefs.size());
            set->defs = m_memory.Alloc<StructuredDataDef>(commonDefs.size());

            for (auto defIndex = 0u; defIndex < commonDefs.size(); defIndex++)
            {
                RestoreStructIndices(*commonDefs[defIndex]);
                ConvertDef(*commonDefs[defIndex], set->defs[defIndex]);
            }

            return set;
        }

        MemoryManager& m_memory;
        ISearchPath& m_search_path;
        std::vector<unsigned> m_residue;
        size_t m_residue_offset = 0uz;
    };
} // namespace

namespace structured_data_def
{
    std::unique_ptr<AssetCreator<AssetStructuredDataDef>> CreateLoaderIW5(MemoryManager& memory, ISearchPath& searchPath)
    {
        return std::make_unique<StructuredDataDefLoader>(memory, searchPath);
    }
} // namespace structured_data_def
