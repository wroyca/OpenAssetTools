#include "DependencyIdentity.h"

#include <utility>

namespace porting
{
    const char* IdentityKindName(const IdentityKind kind)
    {
        switch (kind)
        {
        case IdentityKind::DEPENDENCY:
            return "dependency";
        case IdentityKind::PUBLIC_REQUIRED:
            return "public name required";
        case IdentityKind::ISOLATED:
            return "isolated";
        case IdentityKind::PRIVATE_GRAPH:
            return "private graph";
        case IdentityKind::ROLE:
            return "role";
        case IdentityKind::STOCK:
            return "destination stock";
        case IdentityKind::MAPPED:
            return "mapped";
        }
        return "unknown";
    }

    DependencyIdentity Dependency()
    {
        return DependencyIdentity{};
    }

    DependencyIdentity PublicRequired()
    {
        return DependencyIdentity{.m_kind = IdentityKind::PUBLIC_REQUIRED, .m_naming = {}, .m_role = {}, .m_destination_name = {}};
    }

    DependencyIdentity Isolated(NamingPolicy naming)
    {
        return DependencyIdentity{.m_kind = IdentityKind::ISOLATED, .m_naming = std::move(naming), .m_role = {}, .m_destination_name = {}};
    }

    DependencyIdentity PrivateGraph()
    {
        return DependencyIdentity{.m_kind = IdentityKind::PRIVATE_GRAPH, .m_naming = {}, .m_role = {}, .m_destination_name = {}};
    }

    DependencyIdentity Role(std::string role)
    {
        return DependencyIdentity{.m_kind = IdentityKind::ROLE, .m_naming = {}, .m_role = std::move(role), .m_destination_name = {}};
    }

    DependencyIdentity Stock()
    {
        return DependencyIdentity{.m_kind = IdentityKind::STOCK, .m_naming = {}, .m_role = {}, .m_destination_name = {}};
    }

    DependencyIdentity Mapped(std::string destinationName)
    {
        return DependencyIdentity{.m_kind = IdentityKind::MAPPED, .m_naming = {}, .m_role = {}, .m_destination_name = std::move(destinationName)};
    }

    IdentityQuery::IdentityQuery(const SourceScope& sourceScope, const DestinationStock& destinationStock)
        : m_source_scope(sourceScope),
          m_destination_stock(destinationStock)
    {
    }

    const SourceScope& IdentityQuery::GetSourceScope() const
    {
        return m_source_scope;
    }

    const DestinationStock& IdentityQuery::GetDestinationStock() const
    {
        return m_destination_stock;
    }
} // namespace porting
