#pragma once

#include "ICommonEventHandlerElement.h"

#include <cstddef>
#include <memory>
#include <vector>

namespace menu
{
    class CommonEventHandlerSet
    {
    public:
        std::vector<std::unique_ptr<ICommonEventHandlerElement>> m_elements;

        size_t m_declaration_index = 0u;

        CommonEventHandlerSet();
        explicit CommonEventHandlerSet(std::vector<std::unique_ptr<ICommonEventHandlerElement>> elements);
    };
} // namespace menu
