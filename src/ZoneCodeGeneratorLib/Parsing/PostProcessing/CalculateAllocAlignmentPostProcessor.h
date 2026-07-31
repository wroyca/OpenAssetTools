#pragma once

#include "IPostProcessor.h"

class CalculateAllocAlignmentPostProcessor final : public IPostProcessor
{
public:
    bool PostProcess(IDataRepository* repository) override;
};
