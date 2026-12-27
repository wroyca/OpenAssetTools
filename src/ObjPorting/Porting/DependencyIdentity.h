#pragma once

#include "DestinationStock.h"
#include "Game/IAsset.h"
#include "NamespaceIsolation.h"
#include "SourceScope.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace porting
{
    enum class IdentityKind : std::uint8_t
    {
        DEPENDENCY,
        PUBLIC_REQUIRED,
        ISOLATED,
        PRIVATE_GRAPH,
        ROLE,
        STOCK,
        MAPPED,
    };

    [[nodiscard]] const char* IdentityKindName(IdentityKind kind);

    struct DependencyIdentity
    {
        IdentityKind m_kind = IdentityKind::DEPENDENCY;
        NamingPolicy m_naming{};
        std::string m_role;
        std::string m_destination_name;
    };

    [[nodiscard]] DependencyIdentity Dependency();
    [[nodiscard]] DependencyIdentity PublicRequired();
    [[nodiscard]] DependencyIdentity Isolated(NamingPolicy naming);
    [[nodiscard]] DependencyIdentity PrivateGraph();
    [[nodiscard]] DependencyIdentity Role(std::string role);
    [[nodiscard]] DependencyIdentity Stock();
    [[nodiscard]] DependencyIdentity Mapped(std::string destinationName);

    class IdentityQuery
    {
    public:
        IdentityQuery(const SourceScope& sourceScope, const DestinationStock& destinationStock);

        [[nodiscard]] const SourceScope& GetSourceScope() const;
        [[nodiscard]] const DestinationStock& GetDestinationStock() const;

        template<typename T, typename Make_t> const T& Cached(const std::string& key, Make_t&& make) const
        {
            auto& entry = m_cache[key];
            if (!entry)
                entry = std::make_shared<T>(make());
            return *static_cast<const T*>(entry.get());
        }

    private:
        const SourceScope& m_source_scope;
        const DestinationStock& m_destination_stock;
        mutable std::map<std::string, std::shared_ptr<void>> m_cache;
    };
} // namespace porting
