#pragma once

#include "AssetLookup.h"
#include "Pool/XAssetInfo.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace porting
{
    struct NamingPolicy
    {
        std::size_t m_max_name_length;
        std::vector<std::string> m_kept_prefixes;
        bool m_stock_equivalence = false;
        bool m_resource_conflict = false;
    };

    struct IsolationRule
    {
        std::size_t m_max_name_length;
        std::vector<std::string> m_kept_prefixes;
        std::function<std::optional<std::string>(const XAssetInfoGeneric& source, const XAssetInfoGeneric& stock, const AssetLookup& stockLookup)>
            m_stock_equivalence;
        std::function<std::optional<std::string>(const XAssetInfoGeneric& source)> m_resource_conflict;
    };

    [[nodiscard]] IsolationRule IsolationOf(const NamingPolicy& naming);

    [[nodiscard]] std::string
        PrivateAssetName(const XAssetInfoGeneric& source, const std::vector<std::string>& keptPrefixes = {}, const std::string& role = {});
    [[nodiscard]] bool HaveEquivalentSourceContents(const XAssetInfoGeneric& first, const XAssetInfoGeneric& second);
} // namespace porting
