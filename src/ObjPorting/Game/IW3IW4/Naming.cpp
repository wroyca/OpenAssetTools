#include "Naming.h"

#include <limits>
#include <string>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::size_t MAX_ASSET_NAME = 63u;
        constexpr std::size_t MAX_IMAGE_NAME = MAX_ASSET_NAME - std::char_traits<char>::length("images/") - std::char_traits<char>::length(".iwi");
    } // namespace

    NamingPolicy MaterialNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_ASSET_NAME, .m_kept_prefixes = {"m/", "mc/", "w/", "wc/"}};
    }

    NamingPolicy ModelNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_ASSET_NAME};
    }

    NamingPolicy PhysPresetNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_ASSET_NAME};
    }

    NamingPolicy LoadedSoundNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_ASSET_NAME};
    }

    NamingPolicy CurveNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_ASSET_NAME, .m_kept_prefixes = {}, .m_stock_equivalence = true};
    }

    NamingPolicy LightDefNaming()
    {
        return NamingPolicy{.m_max_name_length = std::numeric_limits<std::size_t>::max()};
    }

    NamingPolicy ImageNaming()
    {
        return NamingPolicy{.m_max_name_length = MAX_IMAGE_NAME, .m_kept_prefixes = {"~"}, .m_stock_equivalence = true, .m_resource_conflict = true};
    }
} // namespace porting::iw3_iw4
