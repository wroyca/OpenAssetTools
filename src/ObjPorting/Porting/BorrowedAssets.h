#pragma once

#include "DestinationStock.h"
#include "Zone/Zone.h"

#include <expected>
#include <memory>
#include <span>
#include <string>

namespace porting
{
    inline constexpr auto BORROWED_ASSET_ZONE = "porting_borrowed";

    struct BorrowRequest
    {
        asset_type_t m_type;
        std::string m_name;
        std::string m_zone;
    };

    [[nodiscard]] std::expected<std::unique_ptr<Zone>, std::string> CreateBorrowedZone(const DestinationStock& stock,
                                                                                       std::span<const Zone* const> lenders,
                                                                                       std::span<const BorrowRequest> requests,
                                                                                       std::span<const asset_type_t> stockOnlyTypes);
} // namespace porting
