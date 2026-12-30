#pragma once

#include "CommonStructuredDataTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct CommonStructuredDataStructProperty
{
    CommonStructuredDataStructProperty();
    explicit CommonStructuredDataStructProperty(std::string name);
    CommonStructuredDataStructProperty(std::string name, CommonStructuredDataType type, size_t offsetInBits);

    std::string m_name;
    CommonStructuredDataType m_type;
    size_t m_offset_in_bits;
    unsigned m_validation;
};

inline constexpr std::array<const char*, 7> STRUCTURED_DATA_VALIDATION_NAMES{
    "none", "constant", "increaseclamp", "increasestrict", "deltaclamp", "deltastrict", "xp"};

class CommonStructuredDataDef;

struct CommonStructuredDataStruct
{
    CommonStructuredDataStruct();
    explicit CommonStructuredDataStruct(std::string name);

    [[nodiscard]] uint32_t CalculateChecksum(const CommonStructuredDataDef& def, uint32_t initialValue) const;

    void SortPropertiesByOffset();
    void SortPropertiesByName();

    std::string m_name;
    std::vector<CommonStructuredDataStructProperty> m_properties;
    size_t m_bit_offset;
    size_t m_size_in_byte;
};
