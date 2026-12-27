#include "MaterialLit.h"

#include "Game/IW3IW4/ColorSpace.h"
#include "Game/IW3IW4/ImageTransfer.h"
#include "Game/IW3IW4/WaterTransfer.h"
#include "Material2d.h"
#include "PixelShaderOutput.h"
#include "TechsetDigest.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <span>
#include <type_traits>

namespace porting::iw3_iw4
{
    struct PassState
    {
        std::uint32_t m_bits_0;
        std::uint32_t m_bits_1;
        bool m_follows_cull;
        bool m_follows_alpha_test = false;
        bool m_follows_depth_write = false;
        bool m_follows_depth_test = false;
        bool m_continues = false;
    };

    struct LitStateRules
    {
        std::span<const signed char> m_slots;
        std::span<const PassState> m_passes;
        std::span<const LitCull> m_culls;
    };

    namespace
    {
        constexpr std::uint32_t CULL_FIELD = 0xc000u;
        constexpr std::uint32_t CULL_NONE = 0x4000u;
        constexpr std::uint32_t CULL_BACK = 0x8000u;
        constexpr std::uint32_t CULL_FRONT = 0xc000u;
        constexpr unsigned SPECULAR_MAP_HASH = 0x34ecccb3u;
        constexpr float IW3_ENV_MAP_SCALE = 4.0f;
        constexpr float IW3_SUN_SPECULAR_SCALE = 0.625f;
        constexpr float IW3_FLAG_SUN_SPECULAR_SCALE = 2.5f;
        constexpr float IW4_ENV_MAP_W = 2.0f;
        constexpr float IW3_SKIN_PROBE_SCALE = 0.3f;
        constexpr float WATER_SUN_INTENSITY = 2.5f;
        constexpr unsigned ALPHA_CHANNEL = 3;
        constexpr unsigned RED_CHANNEL = 0;

        constexpr std::array<const char*, 1> IW3_WORLD_SKY_DIGESTS{"d1abe60b1a1e0c4674947417f15b992a3061b2c5b47fb42508481ba40344ae49"};
        constexpr std::array<const char*, 1> IW4_WORLD_SKY_DIGESTS{"e68c686f69d32fd3db40db7c57073c30988ba90db2d52afa9f75b98664722183"};
        constexpr std::array<const char*, 1> IW3_WORLD_WATER_DIGESTS{"c28c2fc814307c9396918318e83a282d6f6406852545977d03e1318f3183e4bc"};
        constexpr std::array<const char*, 3> IW4_WORLD_WATER_DIGESTS{"6b6a8fd031db27a99ea0429a7a2e277cdde0bd0eb2c174430ef279df2a3ce25b",
                                                                     "3f445e8d0caf396f82449281ee3fdc8c2951ad3461bbfb49918cdc8aad440f0c",
                                                                     "a23ab30d9c913f99372358df624479c22b7555d82c4f6918a2409e4dea678bfc"};
        constexpr std::array<const char*, 1> IW3_B0C0N0S0_DIGESTS{"89a05292965de81bf28f6ecc15f8048324a8d508d1addf25f86df323bd87ce00"};
        constexpr std::array<const char*, 1> IW4_B0C0N0S0_DIGESTS{"b86e534c577c7e2a122bc878e2f609d1ba1a3983b895afb3436ae3902b6d0cae"};
        constexpr std::array<const char*, 1> IW3_B0C0S0_DIGESTS{"48732dcff970d244f35ba42db79bdd0ea6c87d5abf417d33f675627ccba195be"};
        constexpr std::array<const char*, 1> IW4_B0C0S0_DIGESTS{"517d37798b6e79f75947e67b582ab5cbfedd1201b46196ab4b8e3c663539a34f"};
        constexpr std::array<const char*, 1> IW3_B0C0N0_DIGESTS{"1c59ba19ad348f1ceef4b2534e4f693001f5c8952de67fecadd2514813eb660d"};
        constexpr std::array<const char*, 1> IW4_B0C0N0_DIGESTS{"ab6763958cfd655681268218d863de590d4240a0b57b783a2a7fbf1cf9c2abc7"};
        constexpr std::array<const char*, 1> IW3_B0C0_DIGESTS{"fe5015325e331109447145e19d940b3d8ebd8c8c7f401b7a4adef10ff0796e49"};
        constexpr std::array<const char*, 1> IW4_B0C0_DIGESTS{"16a4e95856a8d74d75d879ef7934987f893fe9b525514fb15c3845b7f60f0025"};
        constexpr std::array<const char*, 1> IW3_R0C0N0S0_DIGESTS{"7331203672cd0e15d1b7dffcd5759fe05b83935f193a64dcbbc87076da839ab1"};
        constexpr std::array<const char*, 1> IW4_R0C0N0S0_DIGESTS{"5fffcff68284ce5b30fdff900f798eea5bd28c4eb917136f9e3bd50b91ba3f27"};
        constexpr std::array<const char*, 1> IW3_SKIN_R0C0N0S0_DIGESTS{"b4bf8049e6f8f365af3036aa36f73443476f3985305ac5dd136f7d0602a05201"};
        constexpr std::array<const char*, 1> IW4X_SKIN_R0C0N0S0_DIGESTS{"d10c0ab922b2ca3e94c993c3c1ec7357e293adb43623f4972a7628d2ae917fa9"};
        constexpr std::array<const char*, 1> IW4_R0C0N0S0P0_DIGESTS{"bf72950689e2554793540ba870b1c69320bd82501d0272cae41ee7528b5be8fa"};
        constexpr std::array<const char*, 1> IW4_R0C0S0P0_DIGESTS{"4deff7dcb400ba7337d856d98e91e9c25a07d9ced2bdce4749905ee347e2b612"};
        constexpr std::array<const char*, 1> IW4_R0C0N0P0_DIGESTS{"d00b45a44b2933a978329971348d4b9a2eb30bc24eb096209bd4a59a96481edd"};
        constexpr std::array<const char*, 1> IW4_R0C0P0_DIGESTS{"36868eba75a54e35b4e408a3d211a82f85f030a588f8739dd8f7807a2aa7a1fc"};
        constexpr std::array<const char*, 1> IW4_R0C0D0N0S0P0_DIGESTS{"2bb2af0d90b603b8a58c437c6321828756d5a9c8129a4e7f1e2f7cfb33a3a176"};
        constexpr std::array<const char*, 1> IW4_R0C0D0S0P0_DIGESTS{"d87809ec52ac626dad167ea2e659f57692b78c9496aab21e58dbae271f6a7c06"};
        constexpr std::array<const char*, 1> IW4_R0C0D0N0P0_DIGESTS{"281508514f6a3f040e25337acb17608356aeebcd609999eba9005b505c9d7d8f"};
        constexpr std::array<const char*, 1> IW4_R0C0D0P0_DIGESTS{"4cec2608a306ab960de8a9ffeb4d3c2f844582a2b4a348c37d886b6e4554d4ad"};
        constexpr std::array<const char*, 1> IW4_R0C0P0_NOCAST_DIGESTS{"3ba4102de2f049eab2e37d81ededdaf496ff8da0f59e2e174a9fcfbda17cbe55"};
        constexpr std::array<const char*, 1> IW3_R0C0S0_DIGESTS{"896c6391a6958ecee59bdee8937bb38f0f21b3676936f4c6eae785e2f2f0514b"};
        constexpr std::array<const char*, 1> IW4_R0C0S0_DIGESTS{"1bc3b90eea3f3b51f8c96cb755b2cf9e0a853a9c0789590517b09ef0f6035c41"};
        constexpr std::array<const char*, 1> IW3_R0C0N0_DIGESTS{"a9f467588b9408365822a04f1a8bcf94f20238c61bc6090868b379db01fc56fe"};
        constexpr std::array<const char*, 1> IW4_R0C0N0_DIGESTS{"022b9363c64671f24c72110e293d19b6384ef3129fe581ff18ebd7786f1ac782"};
        constexpr std::array<const char*, 1> IW3_R0C0_DIGESTS{"5a16e84f535c911a125868816061148134290992178deede6a076a464f1ab058"};
        constexpr std::array<const char*, 1> IW4_R0C0_DIGESTS{"f52cb3fdba0dcc0ba5ed7645c0a937d26f7a3d597948171ac172ee5e467ae044"};
        constexpr std::array<const char*, 1> IW3_R0C0D0N0S0_DIGESTS{"0207e751718fc0f024b1a70e9400ad9c00cd318d806a1f369c650bfb71f03b08"};
        constexpr std::array<const char*, 1> IW4_R0C0D0N0S0_DIGESTS{"414550e9e863d8088d639d50e3af3864c13b8ba896341e10dc8647d090ead2ad"};
        constexpr std::array<const char*, 1> IW3_R0C0D0S0_DIGESTS{"930a11de6ccc318ab25f8a20828dd5a754694b54c049be5146f4f16debca335e"};
        constexpr std::array<const char*, 1> IW4_R0C0D0S0_DIGESTS{"7f0fcd7d023270effb72a41fffb35b5b69d48754459a33f041ee69b561ff105a"};
        constexpr std::array<const char*, 1> IW3_R0C0D0N0_DIGESTS{"f4d856ef66d5c2f71e26977baa4c590b8a4c2f38a308b718616b4a1b04f0b3bd"};
        constexpr std::array<const char*, 1> IW4_R0C0D0N0_DIGESTS{"3e6c9f004dffe90df06de02e803c512e35d800a36818dc4f1e95d61138eef910"};
        constexpr std::array<const char*, 1> IW3_R0C0D0_DIGESTS{"c66af2842a9ca8e31dad2d4750f76ec97fae058e0eabe556a7bc9a16fbfc7a11"};
        constexpr std::array<const char*, 1> IW4_R0C0D0_DIGESTS{"251fef02261438701ea357edd0f402b547e55e631f2ac3c4b9e78a1a26dcf973"};
        constexpr std::array<const char*, 1> IW3_T0C0N0S0_DIGESTS{"34dc630419c1c66cb35b9acb704969d05b5c80b9a8e7052846f2e220f7774e94"};
        constexpr std::array<const char*, 3> IW4_T0C0N0S0_DIGESTS{"972ec4509d425f7e3c98562cf04752b41a7f70ed78c4536038aadb99502f2978",
                                                                  "c67f5eb3a9acfd33b4ede8a1e22f947e576cf5ad45eda91673e0dc7c4cf4c1a5",
                                                                  "06a5b76cae1b363d76a65bb5243a9d22e834d4e5d47e404dcc85de59fcee25dc"};
        constexpr std::array<const char*, 1> IW3_NOSM_R0C0N0S0_DIGESTS{"a1f730e9b80070772e298b3241b77f02f5045ef766988bd06a11e7cdab116d5f"};
        constexpr std::array<const char*, 3> IW4_NOSM_R0C0N0S0_DIGESTS{"0acdb1f5e256d1ada2b7ec0cf2c64995461d383e13a1a4813725c604b492b891",
                                                                       "9c9c2f26e74d4dd8e6d6658460db3d1cf7d43a42b4b635a30f99e5470b6cfc98",
                                                                       "deca43e65808d6bd22aa20d9be21006fd9c431f2036002f496b8237bc70a4f48"};
        constexpr std::array<const char*, 1> IW3_NOSM_R0C0S0_DIGESTS{"1f59aed82d0289bc14cb2bb9c5a59810fb47c585609a67796b10370174920361"};
        constexpr std::array<const char*, 3> IW4_NOSM_R0C0S0_DIGESTS{"612fa03a11b359dccd7a612d290c83009cd6cf5fd097eab352c5e7f9b0fab63d",
                                                                     "7400687bd81ef55785cc968b758c81d03a1f5c5638405fbed1b35438a9c3ac60",
                                                                     "8a18c026353fa74462295fe4078bd90faa8230c234dec87c966436c821536c18"};
        constexpr std::array<const char*, 1> IW3_NOSM_R0C0N0_DIGESTS{"5fb7173e68edbb350832b3e0359741fda850a51c2c8c3536ee8f10ed008c2202"};
        constexpr std::array<const char*, 3> IW4_NOSM_R0C0N0_DIGESTS{"237d28dad85ea181b1ee85b08149ef2d76c12d8e1ce99a429b2608c8d4263d02",
                                                                     "810bdd63e57c5530cb2482c5b8db2d4def601fa43010adb865f620248a59f119",
                                                                     "d475dc74083fe90c3f76983d4b64c207185671fe09aa5c415a44d7f3d750940b"};
        constexpr std::array<const char*, 1> IW3_NOSM_R0C0_DIGESTS{"94c09819c6d41bb6efd695666f279bbaf2000b18e3c82eaee647b8814d08b411"};
        constexpr std::array<const char*, 3> IW4_NOSM_R0C0_DIGESTS{"42e8ce9efbfdfa515abdfa2d50fa6969b74ac794967eff2756689ba723acae26",
                                                                   "618ec8bf8c6630a400f20a6a5c9abdd1ed80fb39ef66d7a6400059a19ecf0af9",
                                                                   "7b4cddf1cfd9e7c3d9b74ca6a2d3ef736e64ed191ad1dddbeef1ed66a6281b83"};
        constexpr std::array<const char*, 1> IW3_NOSM_T0C0N0_DIGESTS{"caeefb73bf4ea6ed7cd807d195a42d2a471249c9eaa67416eca0a5a7822719f7"};
        constexpr std::array<const char*, 3> IW4_NOSM_T0C0N0_DIGESTS{"086d8f8793bbfd98dc1c565479f8db90e2ddda7ed18934a4f52a8b0565ed478c",
                                                                     "c107bea0d190ce43b886afa522537d1783cd0ad162ce188ea462d2a41c7faa75",
                                                                     "f30c527b750a5a91e7597d56ff5e05c12b1ca8eb1222a9137f6a7964ddd395d5"};
        constexpr std::array<const char*, 1> IW3_NOSM_T0C0S0_DIGESTS{"969cd9c7c1a9da843ac4d9777f0ee57c821700a62c8506a30524b34e64f34081"};
        constexpr std::array<const char*, 3> IW4_NOSM_T0C0S0_DIGESTS{"b9236b9664c7f399e4b83f8455da55edf324a7c7d2393a538bf9de79b7f3edba",
                                                                     "d9b34c982362b8958b6644a4ad691d9df75c3de3096bfd4d0e73ddb6b6822b61",
                                                                     "fb23677c3e1114c4c69407826e6d5c32fc78f438992a5fb20b82fb081f9f445f"};
        constexpr std::array<const char*, 1> IW3_NOSM_T0C0_DIGESTS{"a87b8e1e659df3afb64d82c5f544d21d84aebe838cfae965fc5f3def326dbe27"};
        constexpr std::array<const char*, 3> IW4_NOSM_T0C0_DIGESTS{"83f62624822a5cca939ed2580768583aeab5aac06676878bdd9e70b2d3733c8e",
                                                                   "977136bdebede493a4ca8027d6280ee37b436e74091503664268f0ceadeeeb71",
                                                                   "c42eb09cd63d175b857137b57386d3a322c9efa94c78aa92aa540f04e63a8aba"};
        constexpr std::array<const char*, 1> IW3_FLAG_T0C0N0S0_DIGESTS{"ccd48dac389812191a324609387ab2679d3b24c90c8262895fd9fcbe749994ac"};
        constexpr std::array<const char*, 3> IW4_FLAG_T0C0N0S0_DIGESTS{"9f54bd8fd3c20dcf57d02760b942fb1baa3f0c1495c0fc0df0a87a70df07e44d",
                                                                       "ade5af9d6a526332e8654221362ffeb582804b0e2d35ce612d0e9865da580024",
                                                                       "c89d69b30d1eb99a45f8e086b43cddbf68cf7c67cf216d934b06904734714ef5"};
        constexpr std::array<const char*, 1> IW3_NOSM_T0C0N0S0_DIGESTS{"85aacd9834a417d005f3aeedccaa6ae7459f246456cc0e0f95b16a55b55be673"};
        constexpr std::array<const char*, 3> IW4_NOSM_T0C0N0S0_DIGESTS{"36dba7bea7bcc38e508f1cfcaf2678d9999ce4f38f353fe45a44fb624927cf36",
                                                                       "3fca92eeffe74ee12911c3efcca18da9e8f992f158144ad8f4c1357c3bf640b3",
                                                                       "aa005fa72631d6aa37d8aaef5f8baf8157d7d997d052b12dd1237ec83d20e12e"};
        constexpr std::array<const char*, 1> IW3_T0C0S0_DIGESTS{"f205f4f60a096fec8b20b58699e3f986cc5130006ce23664b3f0de5316a2c795"};
        constexpr std::array<const char*, 1> IW4_T0C0S0_DIGESTS{"09ca53fc21eb4d2aeee2128e0414923d098b2f73473e5f88a6440ef7c7184df0"};
        constexpr std::array<const char*, 1> IW3_T0C0N0_DIGESTS{"4d223416c6660c8ee25cf50abd1a760c0e2ea74d70841741352faeb1427502ea"};
        constexpr std::array<const char*, 3> IW4_T0C0N0_DIGESTS{"0dc08951847a3694cacd93a85d0c649b086b01d843ee4d927530233f95bd3243",
                                                                "01870d77662e03acabfd575a8b8ab8277fc6175375a3ec4c98725d5631f6247e",
                                                                "2c450bcc5fa00688d74bd15a1191cb1fa36bf9a4f30776b8feb1d7539cb485f9"};
        constexpr std::array<const char*, 1> IW3_T0C0_DIGESTS{"ea6f22ab8d404a6916c1d5cb2e3a266c484ef773211fbbc4e4712a050394b2c4"};
        constexpr std::array<const char*, 1> IW4_T0C0_DIGESTS{"50397691968e46fa9b43a59191a89f461357c4acb96c40baea56321df3d785a5"};
        constexpr std::array<const char*, 1> IW3_WORLD_AMBIENT_T0C0_DIGESTS{"97cf741f630f1a96c63a4e43265ec34e35cefac52a4a9dadb5f43ad59bb7261f"};
        constexpr std::array<const char*, 3> IW4_WORLD_AMBIENT_T0C0_DIGESTS{"86aa69ac3d84ad06d7bdac7be1e55349cf861c2c0d6743504314d6289213078f",
                                                                            "b1765dac2a11ca5107e80ad7935575c50747adbeabf151e70193667e6ab9d4b3",
                                                                            "c93d2f95e324b02e047af06fa0e97d5246e175507802e9589839b03d236ba9b5"};
        constexpr std::array<const char*, 1> IW3_WORLD_TOOLS_DIGESTS{"6a08f8d36e240954613ea7731a7a5b321c3bb8588940190e2fd025ac5e0834c9"};
        constexpr std::array<const char*, 1> IW4_WORLD_TOOLS_DIGESTS{"99ce2c687815d466fcec8a11b48f1ab44f59b7812e440cae2d859170b8aca216"};
        constexpr std::array<const char*, 1> IW3_WORLD_DEFAULT_DIGESTS{"a0c92b9b9afac7000ada896bdca2decf609422d7673cb011449dd7bc7e6a3d8a"};
        constexpr std::array<const char*, 1> IW4_WORLD_DEFAULT_DIGESTS{"7528b84ffc06c6b439b3a2564c21056c1bf37f9666fa668bdfb734a24a1a5064"};
        constexpr std::array<const char*, 1> IW3_UNLIT_ALPHATEST_DIGESTS{"9e2cad2992c884f6f4d760547414255608dcc62f66bb92acaecfd8f79f9fda20"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_ALPHATEST_DIGESTS{"389cf778b96ecbeb6c18f1bd73ccbeaa833a0fa8a50dcdacaa16d0ba1249f73e"};
        constexpr std::array<const char*, 1> IW3_UNLIT_REPLACE_DIGESTS{"8254d0f70396147401621da10acebfed56525af81aeb93c7712f9e96d20d2b2d"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_REPLACE_DIGESTS{"6374230e4880180ed55ba31bd049c7ff03a0a37717ec6befde7f9fa3c1e7a44e"};
        constexpr std::array<const char*, 1> IW3_UNLIT_MULTIPLY_DIGESTS{"a8e4ed68e1b80949b1c876c8e6b100dc6f6f8f256a30a7a38451fa98308a7b4d"};
        constexpr std::array<const char*, 3> IW4_UNLIT_MULTIPLY_LIN_DIGESTS{"0ce1fea1a6209dd04c60c3e0835962414a61a507100bb89b6630b0fbd3a15aba",
                                                                            "332d71a50f09e3bd990bfb2bda11b1cede3e7dc56393cf37acc5ce272048b68e",
                                                                            "508a9c48ffccd5cd8c6cc92e228d3d3ae04b466daf731160891df70749391548"};
        constexpr std::array<const char*, 1> IW3_WORLD_A0C0_DIGESTS{"d9f4594a2b52d696e9144fb1f52f1aab52a4eb33ee5d51d50fcde6dc822da0f7"};
        constexpr std::array<const char*, 1> IW4_WORLD_A0C0_DIGESTS{"9f14d53862d8d24366b142815aecd656693e2f819423285c3d4667b0b45c6f72"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_FALLOFF_ADD_DIGESTS{"89941da4f01a4803826c4b7257067c478612c28a98090af9a24c11a547ba65ba"};
        constexpr std::array<const char*, 1> IW4_WORLD_UNLIT_FALLOFF_ADD_LIN_DIGESTS{"f4eb95c34c0cdf63e6a92825a94088adec668f073e0e988b79c290602371e619"};
        constexpr std::array<const char*, 1> IW4_WORLD_UNLIT_FALLOFF_SCREEN_LIN_DIGESTS{"cd6932a3531687dde95ed915f5d500dddd36722bc69c3a6e19f812211438117c"};
        constexpr std::array<const char*, 1> IW3_WORLD_SHADOW_CASTER_DIGESTS{"88dc4ec4dfe9227ee58a0f60c153c8ae6f8510d5a091e25c234b40658961c782"};
        constexpr std::array<const char*, 1> IW4_WORLD_SHADOW_CASTER_DIGESTS{"363b761bbf11ff0f232e99890d18fe0197c666d7ce3e118c3fc0379126c6eeb3"};
        constexpr std::array<const char*, 1> IW3_SHADOW_CASTER_DIGESTS{"e1c8efbf72689415c0813346f2ec746e992cdfe7e2f69a2e1c0b07b9d2e58d77"};
        constexpr std::array<const char*, 1> IW4_SHADOW_CASTER_ATEST_DIGESTS{"002198ae142af06aaadbd32262e07d3b14ccd9bf7de69e7658f4cb0c6b0ac389"};
        constexpr std::array<const char*, 1> IW3_AMBIENT_T0C0_DIGESTS{"fb5d181bcac6da27347d248854238b95f7f0dbc7b060ca26167dff34a4a0b1d8"};
        constexpr std::array<const char*, 3> IW4_AMBIENT_T0C0_DIGESTS{"caa86cae3fdd947f4cf11cb55a4b79dc705e30025319c643ce140d932a2bd89a",
                                                                      "48b28722e6eba13a99defc1eb47036b82f157e9665f2fc1088ef7d1a5fbf50da",
                                                                      "eca4e9f6bcf530e7ca8b729ed84609b064c429e46a2e1656e103bcd0a237b2ca"};
        constexpr std::array<const char*, 3> IW4_AMBIENT_T0C0_NOCAST_DIGESTS{"bf7dabdc5279179f581a73144a40f5899a05cfe0f0352de5a213ecef2714a4a7",
                                                                             "b0467d951eb698da584793dde2f83334fa3a6234e46d582da4b7eeeb41191716",
                                                                             "3af1418f7635881965c7647722f1163507b67353560cf79cc2ecd2c5c6673b22"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_MULTIPLY_DIGESTS{"b735ad5e31fd5525e2203855fca45c82f7fb4fa9ac240aa340e78f02911e7f64"};
        constexpr std::array<const char*, 3> IW4_WORLD_UNLIT_MULTIPLY_LIN_DIGESTS{"bc0e5dc45b9a44982164d7a261a5bcdc724f9cc8416443612a31fdf38b2bb075",
                                                                                  "02a683abc63c556a9d686a81a03eccbec254e9ca4a2043cd15445308a441936a",
                                                                                  "6fb4a80c25f1fdd93254b35b0bcd5bb760fe06e60699b3d78ecaa50b5714df5c"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_ADD_DIGESTS{"2b170d8aedef1b3891e19ab02d16cb20f9ded6c8b18939a545d859e9331311ee"};
        constexpr std::array<const char*, 1> IW4_WORLD_UNLIT_ADD_LIN_DIGESTS{"97463844a10026087bfb41d14f2ad9b3996a6d50a2f86ec8485fda9709f7d34b"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_DIGESTS{"40a966a12d0057e3158d120ba0ae4d6b9f95ed636c1ff03c16dd324429d59744"};
        constexpr std::array<const char*, 3> IW4_WORLD_UNLIT_LIN_DIGESTS{"d2055cfada51aee0ebc11665567c77997dfcc6b5418b25b9fdaf6f8f605ce2fd",
                                                                         "97231d46d69d3524b680d561a38727b4fe49d6f89edafe71475222939fb9d923",
                                                                         "8a1579cdf29a05dbc5c8dbabd8c6f97cec4a5c293d39384db1028c426f5cfad0"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_DISTFALLOFF_DIGESTS{"8ae4255357db9716c9823535560b4e928c9c676aa68a6f5acc5026a41ec19de4"};
        constexpr std::array<const char*, 3> IW4_WORLD_UNLIT_DISTFALLOFF_REPLACE_DIGESTS{"617e58f336ceb3dfe6d87c59ac5cd2f79dcadc8dac1479ee4eea7d3fbfd45731",
                                                                                         "e57f5cf01ac88cf722236758b80cb0eff8a17ef90929c7fc1fb53815954e762b",
                                                                                         "0f51edf6b3d19c73628d4b9a2293cae6bf1dc237e08c3b222fd325fd48263d72"};
        constexpr std::array<const char*, 1> IW3_UNLIT_DIGESTS{"c5327cc2003145589ee2ec0a2bf20ae784aac7988f86e9586e9211f82981ed63"};
        constexpr std::array<const char*, 3> IW4_UNLIT_REPLACE_LIN_NOCAST_DIGESTS{"3e08b52f6f5ce0d91fbf57fce48e559312e3d52c4f5d705469bb045174829a30",
                                                                                  "872f5b12d150ed478bdbca47e7243c8877744a29c13661aae9ea12843233f43d",
                                                                                  "d57944b16a789ee58f1cd93da039e1408874ff93baf58dcc456c90c4c10747a5"};
        constexpr std::array<const char*, 3> IW4_UNLIT_BLEND_LIN_DIGESTS{"3e08b52f6f5ce0d91fbf57fce48e559312e3d52c4f5d705469bb045174829a30",
                                                                         "872f5b12d150ed478bdbca47e7243c8877744a29c13661aae9ea12843233f43d",
                                                                         "d57944b16a789ee58f1cd93da039e1408874ff93baf58dcc456c90c4c10747a5"};
        constexpr std::array<const char*, 1> IW4_WORLD_UNLIT_SCREEN_LIN_DIGESTS{"de63cb71121c79330b53b4c0be62ad461fe8f9f2d95af3f107f91fd6249e2f7e"};
        constexpr std::array<const char*, 1> IW3_WORLD_UNLIT_NOFOG_DIGESTS{"bcd8d9cc2fd4ab78920739952c495ba3b0e371685211159212c1d695b51f3ac9"};
        constexpr std::array<const char*, 1> IW4_WORLD_UNLIT_NOFOG_DIGESTS{"f93bc95da93637f4a25094f5a6ffa5d370adbcfce1f81441a62e15cfb8d7b08c"};
        constexpr std::array<const char*, 1> IW3_UNLIT_NOFOG_DIGESTS{"bcb3a6988146a89436a676b9ff324b54631f6e39e79df50eba38c9c446d7c226"};
        constexpr std::array<const char*, 1> IW4_UNLIT_NOFOG_DIGESTS{"de0b8c95d936bd8d9394f6651cf3a4ef803a2334d90efd0567ffd341b65e9d5e"};
        constexpr std::array<const char*, 1> IW3_UNLIT_ADD_DIGESTS{"5e089462a4bb1e43f9f0117d75481cdf5885581232d23612b73bda9f144c30b7"};
        constexpr std::array<const char*, 1> IW4_UNLIT_ADD_LIN_DIGESTS{"9f7c323a8ea35592ef82e24d2f4433160f9477cdc465794533f5b5e2e669eaa7"};
        constexpr std::array<const char*, 1> IW3_EFFECT_DIGESTS{"276bd3637056b10ebdd73c0242f944f85150577fa269858d12fa1704cfe977d7"};
        constexpr std::array<const char*, 1> IW3_EFFECT_NOFOG_DIGESTS{"19dfadc8f3f00f3c477d65e1b7e4bc0ffe12c8b9e0b92ef337d24657a722ed9c"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ADD_DIGESTS{"b984db9f5b030b6c9ab794b90c5f101650a310921d26ae3b35c08a52fb99940f"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ADD_NOFOG_DIGESTS{"6341baf49148ab5a94ce4e5ed04c62e348e3bc8ffef42a4cd3c58761d64bcac0"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_DIGESTS{"0e422c892c37449294a2ebd05a341e0f0eb1e787e3d29fe24d8a37378a50803b"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_NOFOG_DIGESTS{"dbf908edc37a636feff1f997f5578123cb713bdfde881f0b1909766799c1759c"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_ADD_DIGESTS{"4a0736343f097c42b86ae4f8fa9e82ca38538389d892c855bae446555f3155a1"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_ADD_NOFOG_DIGESTS{"da992cf660b4110c2224699d615e9924d4946e03e76f3d50a1e0a631866eb3c7"};
        constexpr std::array<const char*, 1> IW4_EFFECT_BLEND_DIGESTS{"e2e8d6ddb2dfef9c3b601307b4818ccc99a6a4cdd7c980bdf1b7aeb4774eb4e6"};
        constexpr std::array<const char*, 1> IW3_EFFECT_FALLOFF_DIGESTS{"56868d8bdd3299de8ec083622684d39377adfed9a0b3ccfa8e4a744f50dc1611"};
        constexpr std::array<const char*, 1> IW4_EFFECT_FALLOFF_BLEND_DIGESTS{"f3695e6b77b75a5e719d866e907f08c2df06a27da7a8717f009326a9fe0c2ae9"};
        constexpr std::array<const char*, 1> IW4_EFFECT_BLEND_NOFOG_DIGESTS{"13efd9629f9c804dc5f8f593b1ffbef960323123c536f35906a35c5470043ef2"};
        constexpr std::array<const char*, 1> IW4_EFFECT_REPLACE_LIN_DIGESTS{"720053a07382c26b7f9a28dda8dbbc6ebf4c19bfdf5aa078c970cb68c4b312a9"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ADD_DIGESTS{"cfc5edad200c88d53b24d98bf6e75d4068834677407135f94662cb007936875c"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ADD_NOFOG_DIGESTS{"3f34e0206b29fa28c8fa42f42a114e0c8d02f37bc73bbf04c7d9c6216a095963"};
        constexpr std::array<const char*, 1> IW4_EFFECT_SCREEN_DIGESTS{"d17d99dbfd6c7932ce1cd58934c7656420b6449b4641e27c396df18605f34226"};
        constexpr std::array<const char*, 1> IW4_EFFECT_SCREEN_NOFOG_DIGESTS{"16d202f7d43b23c5732a73814629cda8566796c1bda39c00e7730d9b7e7e8079"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_BLEND_DIGESTS{"39ace7eb3289a8671abfc1dd80002ad2a7056510ffb1793527e61da9ce7cdff1"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_BLEND_NOFOG_DIGESTS{"7d50fb8a0bd1942a6e740e1a555b6a4b61b4a7368cf5b05d18363aeabc10b901"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_ADD_DIGESTS{"694857cd78bce1166edf4b177453493bc8be8ad3637bacdac9e247da143ce57d"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_ADD_NOFOG_DIGESTS{"52ba24248e271df4f1b5a3cf257f74af42e6a51c8c7d45b5dd7660178df16782"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_SCREEN_DIGESTS{"634428388460bcd921ff23df3e970021d6c3f256b07f6ad521f095ab85756308"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_SCREEN_NOFOG_DIGESTS{"2321512d0adb68d5bbd4790bb256017508730e1cd7b560e0189dcfb4df95ffbb"};
        constexpr std::array<const char*, 1> IW3_REFLEX_SIGHT_DIGESTS{"101f5aab37f097b5ea26d61c4ce0b2fedc01d2848402bd21fda3878508892d2c"};
        constexpr std::array<const char*, 1> IW4_REFLEX_SIGHT_DIGESTS{"92f144f864b59215cdffceee6dea95d449cbb4acf60d76479c6177a7a9efcbf2"};
        constexpr std::array<const char*, 2> IW4_R0C0N0S0_NOCAST_DIGESTS{"432589639a182a86a3e7e3aadf2fe649fe0e89e185c85056214f9fe0c7f0afa2",
                                                                         "06a1910d4357e5f6d2edd7274b6868c713a246f7756243e8a2afb8e4652cc1a5"};
        constexpr std::array<const char*, 3> IW4_R0C0_NOCAST_DIGESTS{"39dc2a0ddfee6c272f4b7fc9305ff16f5bba581cc741a4b8720cf47c22013166",
                                                                     "28428fffbf09c0d25aa7285ed2ffa0911b196a61f272631febc4019a23053ce3",
                                                                     "d5f654c86a018e46feb67772e205784fd4396a143dbc668ea4e88a1644ab20c8"};
        constexpr std::array<const char*, 3> IW4_T0C0S0_NOCAST_DIGESTS{"52ea568b4a0bd9d388be0256a38f8eb18e0efab584fe334a3af238f442b8161f",
                                                                       "975b90440a379f0721f3c8673fc57a5c978213867211a360eec22460f0bcec0c",
                                                                       "d9981d48a087780a8d7361514fd64a4414e8e7c35fa6b3b2700a245ab20b220f"};
        constexpr std::array<const char*, 3> IW4_T0C0N0S0_NOCAST_DIGESTS{"514af42cfdbba7ea15fdac8adfecfc0e6c111dec470ad0a6e10fe37b59d31da3",
                                                                         "fa7cf1b37d4494c6c6c78cbe760104478e7979af1d92a0b972d173a9d3d13a30",
                                                                         "8c954334482114dbb669ce8d1af7c6ffd98591dd2e27adf5eab11f9cbac1ca63"};
        constexpr std::array<const char*, 3> IW4_T0C0_NOCAST_DIGESTS{"cf29678d19055118c5cce47a13516858b99fc5b28727632dffce077d1e4d88fc",
                                                                     "3437615c0583b7dbce0149ec1bc9069638b0a3f987dee6a9756a0995f4557e2c",
                                                                     "d682b9550bf8067ae90c96fa600446161ab3e45aeaa1e24f41608b27d7a616ff"};

        constexpr std::array<const char*, 1> IW3_WORLD_R0C0N0S0_DIGESTS{"024692bc13373953112916978aa2bff2988b722aa1b72556d844a21da40b21ef"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0N0S0_DIGESTS{"7420101210c2043d08e9c3e7560ad7c79ad09a60e6c51275c0cc7b4def5b886f",
                                                                        "766f7d08069588518e90e8bd62bda2f8857b83026acc157a5ce630c619829e88",
                                                                        "62530b01b7d16e9f6fb621681adc23754b1a77f5bbdb144995f07ad5758b7038"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0S0_DIGESTS{"c330c723a9cf7de11210d88d2cde9ba9d467f87f4a9b0e7216f4992183be11a1"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0S0_DIGESTS{"2d9e9dc32a1592d32cff1c7f645bd534caf2c9bfff0f8f1d7636d8ea594ad47b",
                                                                      "a9a0de2abe9837617066abd4aca864089f891546d2d6847837ba8bee0ff1d82d",
                                                                      "db08a0744a07977e81f46c10b35b4f29e8b6a0beef205086ab19267e7b22ee92"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0N0_DIGESTS{"e1c29b293a70316a1c087564a3fce7a40da72b0786f20d2e341cbb0ed4b3fbea"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0N0_DIGESTS{"52d82f707bc46ec6e3a13ebc3b9f37e9f61d8c154072138dab322a5139b5e7db",
                                                                      "034a9eac36f7166d34f679c3e1c4fa9e97f8989de2f06944e803783845b2e97f",
                                                                      "bd2b3ae18227da968f8824da41f55f61702788294d2266350d3712baa16e3285"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0_DIGESTS{"4af8f45abce79f53f3791d1aab9e5b90788b79f5d961830a807df873bd016d6d"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0_DIGESTS{"a98c46f14bc34cf330f7503e1e672b7eff4f5205c4b3ca39633a5512824ba05b",
                                                                    "c3bd13698909cac72c47be35aa571ca3ae661aaee89a41aa06158bb107bfbbaf",
                                                                    "92495c0e7526587c8b671c1f2715ed6dde0aba887758b5940bb1c28af1931946"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0D0N0S0_DIGESTS{"558a2e21cad67210f29ead5245453df5bad7f56a55574b230c06c81f21546a89"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0D0N0S0_DIGESTS{"ffa2c21e551b31f523acf676bde6a80cacf1c0e05dff7ffa265b8ab5663fb37b",
                                                                          "423557644e5b26004772d5b68c4fa5c2082f610208721d9022f4e435e7622757",
                                                                          "37f1eb5c6b55049b16276bdfa8d4670b34f6f0e889b6c5506ab97775bae944f2"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0D0S0_DIGESTS{"e4ac51be1e787242d68803e3bed7baeac5fc9cfbcde478ba0d24e5edc221eb2f"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0D0S0_DIGESTS{"b4ff55e3bf60e238269076f31d7a0db32d050b45c2a410b08df8f143baab24d5",
                                                                        "721484bcca28535d3ff072f37dc02c28ebb8f6f1a8d076ef0728ca2ebfce8e6a",
                                                                        "2db40921eed19396f02004e216bd83275cb53e6d099d72e5998988f0ca450042"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0D0N0_DIGESTS{"666ab961394fb041d05d2b672022b30d5a4e2cde7bd17270be661ca631506c6a"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0D0N0_DIGESTS{"c59b0e392848d55cf21f3917e6fd03ff8ef79fa4a72879f3fb9fbfb1c1db2217",
                                                                        "cec8a46579fd7b9492d54dd2e668c997ef550a7ff67aa4d3d8dc0fc5418a1397",
                                                                        "573d8b9a04fef03c4ac9b8e68beb5e2e90d26bbec4d4d40556dcb34e35c35fa1"};
        constexpr std::array<const char*, 1> IW3_WORLD_R0C0D0_DIGESTS{"509c0006e0a2d76f7c87904120d841758ab33e89704b338e3819d8ecccadf02d"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0D0_DIGESTS{"c3171ef8ad7d77ee99f9ec067b413dcfe06c1c7c298f2807922f81565d4092d8",
                                                                      "bd97dcadfd18e990546f6aa34e4deefbf7b7b9ba6b715bccf5006d79e30a710e",
                                                                      "18fdc1fc3a30924d0afc0e47116395e317ad303eee86d1669ba1018a24dc4182"};
        constexpr std::array<const char*, 1> IW3_WORLD_T0C0N0S0_DIGESTS{"64a7e8002208ebdc031383d637d2a0265bd3668c05f4eaf7038565591388a396"};
        constexpr std::array<const char*, 3> IW4_WORLD_T0C0N0S0_DIGESTS{"def3412f9867a7bfc51660354755a21d6c467054efd48fdf00aacb6ef0850195",
                                                                        "ebd4b58c27a91738caaeffbaa871a70ae1c039ba27a2dfabfca96528a8d8b8b8",
                                                                        "f4b7d59a63aef92b6c5ef59bee6ea2a779a2700b8b59a7bfcf351d6d7df79cb8"};
        constexpr std::array<const char*, 1> IW3_WORLD_T0C0S0_DIGESTS{"7e569ecfddb08f88c53cf96dcd4892bd370961460868e4f05698fba0b089ba5a"};
        constexpr std::array<const char*, 3> IW4_WORLD_T0C0S0_DIGESTS{"50f34fa8f034cd99221cd4c6b121175017be1937c85cd5c890784d384f005325",
                                                                      "4e4dc6d38a47a869936bcc94dce13006fb75f23e44510f791b0e92925838e89c",
                                                                      "d6cb119e1ec137812d98c69286ad8e4abafe7effc4c843c9b183363c371edefc"};
        constexpr std::array<const char*, 1> IW3_WORLD_T0C0N0_DIGESTS{"f2ae2b3d145a70541833486877a5abfb66d262c7de31d1d9270fa38c6320122c"};
        constexpr std::array<const char*, 3> IW4_WORLD_T0C0N0_DIGESTS{"9a7dcfb3c3b2a6105ff49b889170d4ab5f422afd1ce6a84806c5f917cf7419a9",
                                                                      "e25107ca75795daf6cb0144b8e709aded4ac65f579ee1f993ea13eca515f39d3",
                                                                      "1d4d778c52f2f937a4c31f935cc2f9d1b7f57d7ec1e6d8a9a5d74bc1d8fce57b"};
        constexpr std::array<const char*, 1> IW3_WORLD_T0C0_DIGESTS{"0bc666fffb2664bded049e63d3a29ed5854782c985ebf3662e44faa796211511"};
        constexpr std::array<const char*, 3> IW4_WORLD_T0C0_DIGESTS{"529bf3a922ded34273e2aa78ddf88684bc4c652b9faff5f5480cfe9d53fc5c33",
                                                                    "58c65477469d23068fa7e7e6d4065b73aac69b8ff98e23e561307ac8ae7a528e",
                                                                    "dcbed17164104065fb764533fb44809905a93313403acccb1597046441544d59"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0N0S0_DIGESTS{"3c5d39e237fb90e92f05d23e49faf118e584293ac921bcb6043cc0c9252ae029"};
        constexpr std::array<const char*, 1> IW4_WORLD_B0C0N0S0_DIGESTS{"e5a97b499eccb11599d562aeaf6d29269d21f86effd8e457f89be145b6ed2eb8"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0S0_DIGESTS{"a9cf537efdcd5ccb7fe2772b6919f132a0888d938417e2fe937603dd95c3e883"};
        constexpr std::array<const char*, 1> IW4_WORLD_B0C0S0_DIGESTS{"6f78177527d7db5291b055efae14a9777431333530850900f57cf1bbabcb6915"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0N0_DIGESTS{"7c05dc57daa6d896d7101b0185115e1bbc933d88a61f261576c62b206cc5d38a"};
        constexpr std::array<const char*, 1> IW4_WORLD_B0C0N0_DIGESTS{"3f9771bc5dcab0dfaece0e6a67c876eea2c947fde94360dd3f7352636445b4f8"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0_DIGESTS{"9f0e6e83b766db2a3f7db2043ef829d35c1ff3461e3cb50a945690ff5b817c80"};
        constexpr std::array<const char*, 1> IW4_WORLD_B0C0_DIGESTS{"0969cb9738fbe4797274a1aeba64facbd05cee8e3e401a5f4c9fec9bb1a14242"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0D0N0S0_DIGESTS{"aa7d7c9ee0338aecdfc9786e785ff5ea64724b59008e7fe8d755814929b1a82a"};
        constexpr std::array<const char*, 3> IW4_WORLD_B0C0D0N0S0_DIGESTS{"feee9ab51fdeee00ff03b60381923da54001da307abfa879523e7baf344ecbab",
                                                                          "c94ff5b5c700102dda2902b167496e2be19c0d220d942b338e6659095d3bc4cc",
                                                                          "967df9aec99dd105983c1352ded26b3ad418b8f7b7618a5592bfaf98bc32883f"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0D0S0_DIGESTS{"4839e3bd7ac7de307bd84b28d83eee072a0fd425cff53bdd5e33e53f746a1fa2"};
        constexpr std::array<const char*, 3> IW4_WORLD_B0C0D0S0_DIGESTS{"642c815494aac1c88580d165e40a4d9f5684d1109c17bf1c88def5b2428221da",
                                                                        "cb5a6196874fee9c576f51dc0421e9332df9d9fccbd458ba3cc58ee81264347f",
                                                                        "989e62103fcca533b43e0204ecbed9fcd49504f8914642daa4f0e3c00ba925e6"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0D0N0_DIGESTS{"7ffd7dbf2df9fb31ac2ea406e0b3bfd68c870de0bddee2765b8969d83bec9bca"};
        constexpr std::array<const char*, 3> IW4_WORLD_B0C0D0N0_DIGESTS{"cc4e7da31f8fac67009ca45adcbe2070a9f7169e93e40cae1137b9f2c513b423",
                                                                        "a6796bdd53d314cb981c7d78710062a7e42077e7b849ac9cfd673404ba441ce5",
                                                                        "9f6032b3fa79907289749e9001a4de90f4edbf963dd13bc29de60781778dafb2"};
        constexpr std::array<const char*, 1> IW3_WORLD_B0C0D0_DIGESTS{"6dee6d9a738ce7aaff43018e965ff07b4537b05bedc164c686dac11986ae302a"};
        constexpr std::array<const char*, 3> IW4_WORLD_B0C0D0_DIGESTS{"6dd193bad8fdb565075741df0d2e5f3c491ea05b695f0369fde386da751ba851",
                                                                      "b6bb14daffb23a41982381df793c08e0e8a646e7ef985d7707296b8801040159",
                                                                      "9e7bfd8a850f5a91f33bf642477809c5f3cca1be87bfecae4ded475cf759faeb"};
        constexpr std::array<const char*, 1> IW4_WORLD_R0C0N0S0_NOCAST_DIGESTS{"4736d0627339e4846a88e2f3d2d4cd85eccb9b5b89716df62c45704cb141c7f3"};
        constexpr std::array<const char*, 1> IW4_WORLD_R0C0S0_NOCAST_DIGESTS{"6a1bab0cd910f42da22006b25eb533c30855f066af5ea3472bd8a31622558ccd"};
        constexpr std::array<const char*, 1> IW4_WORLD_R0C0N0_NOCAST_DIGESTS{"998eee17e171a2f9ee051825b05cba070228acb8420bb98f2226c58b33204b12"};
        constexpr std::array<const char*, 3> IW4_WORLD_R0C0_NOCAST_DIGESTS{"3ed7675927b80b1fb993e6c90e27cec8addaab41d259bf73956e9280bb8da4f4",
                                                                           "dad1fe3629d614b1561a64cfa20e1fef068034e9d47a798726675f6720fc8bde",
                                                                           "4b61c5503dd0f87b3c670e98964127621444e7cec5078c6551180ac78f1de50e"};

        struct LitSortKeys
        {
            LitSort m_sort;
            unsigned char m_iw3;
            unsigned char m_iw4;
        };

        constexpr std::array BOTH_CULLS{LitCull::BACK, LitCull::NONE};
        constexpr std::array BACK_CULL{LitCull::BACK};
        constexpr std::array NO_CULL{LitCull::NONE};

        constexpr std::array IW3_LIT_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000003du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128928u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128941u, .m_bits_1 = 0x0000002cu, .m_follows_cull = true },
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_LIT_SLOTS{
            0, 1, 2, 3, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 4, 4, 4, -1, -1, -1, -1, 5, -1, 1, 6, 1, 1,
        };

        constexpr std::array IW4_LIT_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0xe49e490du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000003du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x58128922u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_LIT_SLOTS{
            0, 1, 2, 1, 3, -1, -1, -1, -1, 3, 3, 3, 3, 3, 3, 3, 3,  3,  3,  3,  3, 3,  3, 3,
            3, 3, 3, 3, 3, 3,  3,  3,  3,  3, 3, 3, 3, 4, 4, 4, -1, -1, -1, -1, 5, -1, 3, 3,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_LIT_NOCAST_SLOTS{
            0, 1, -1, -1, 3, -1, -1, -1, -1, 3, 3, 3, 3, 3, 3, 3, 3,  3,  3,  3,  3, 3,  3, 3,
            3, 3, 3,  3,  3, 3,  3,  3,  3,  3, 3, 3, 3, 4, 4, 4, -1, -1, -1, -1, 5, -1, 3, 3,
        };

        constexpr std::array IW3_WORLD_LIT_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00124812u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128928u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128941u, .m_bits_1 = 0x0000002cu, .m_follows_cull = true },
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_LIT_SLOTS{
            0, 1, 2, 3, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1, 4, 4, 4, -1, -1, -1, -1, 5, -1, 1, 6, 1, -1,
        };

        constexpr std::array IW4_WORLD_LIT_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0xe49e490du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00124812u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x58128922u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_LIT_SLOTS{
            0,  1,  2,  3,  4,  -1, -1, -1, -1, 4,  4,  4,  4,  4, 4, 4, 4,  4,  4,  4,  4, 4,  4, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_LIT_NOCAST_SLOTS{
            0,  1,  -1, -1, 4,  -1, -1, -1, -1, 4,  4,  4,  4,  4, 4, 4, 4,  4,  4,  4,  4, 4,  4, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, -1,
        };

        constexpr std::array IW3_WORLD_ALPHA_TESTED_PASSES{
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x1812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x1812b128u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_ALPHA_TESTED_SLOTS{
            0, 1, 2, 3, 4, -1, -1, 4, 4, 4, 4, 4, 4, 4, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, -1, -1, 4, -1,
        };

        constexpr std::array IW4_WORLD_ALPHA_TESTED_PASSES{
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0xe49e490du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x5812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x5812b122u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_ALPHA_TESTED_SLOTS{
            0,  1,  2,  3,  4,  -1, -1, -1, -1, 4,  4,  4,  4,  4, 4, 4, 4,  4,  4,  4,  4, 4,  4, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, -1,
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_BLEND_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1, 2, 2, 2, -1, -1, -1, -1, 3, -1, -1, -1, 0, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_BLEND_SLOTS{
            -1, -1, -1, -1, 0,  -1, -1, -1, -1, 1,  1,  1,  1,  1, 1, 1, 1,  1,  1,  1,  1, 1,  1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2, 2, 2, -1, -1, -1, -1, 3, -1, 0, -1,
        };

        constexpr std::array IW3_WORLD_ADD_PASSES{
            PassState{.m_bits_0 = 0x19288922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x18128928u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128941u, .m_bits_1 = 0x0000002cu, .m_follows_cull = true},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_ADD_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 1, 1, 1, -1, -1, -1, -1, 2, -1, -1, 3, 0, -1,
        };

        constexpr std::array IW4_WORLD_ADD_PASSES{
            PassState{.m_bits_0 = 0x59218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x58128922u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_ADD_SLOTS{
            -1, -1, -1, -1, 0,  -1, -1, -1, -1, 0,  0,  0,  0,  0, 0, 0, 0,  0,  0,  0,  0, 0,  0, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1, 1, 1, -1, -1, -1, -1, 2, -1, 0, -1,
        };

        constexpr std::array IW3_ALPHA_TESTED_PASSES{
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0x0000003du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x1812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x1812b128u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_ALPHA_TESTED_SLOTS{
            0, 1, 2, 3, 4, -1, -1, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, -1, -1, -1, -1, 6, -1, -1, -1, 4, 4,
        };

        constexpr std::array IW4_ALPHA_TESTED_PASSES{
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0xe49e490du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x0012b012u, .m_bits_1 = 0x0000003du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x1812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x5812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x5812b122u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_ALPHA_TESTED_SLOTS{
            0, 1, 2, 3, 4, -1, -1, -1, -1, 4, 4, 4, 4, 4, 4, 4, 4,  4,  4,  4,  4, 4,  4, 4,
            4, 4, 4, 4, 4, 4,  4,  4,  4,  4, 4, 4, 4, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, 4,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_ALPHA_TESTED_NOCAST_SLOTS{
            0, 1, -1, -1, 4, -1, -1, -1, -1, 4, 4, 4, 4, 4, 4, 4, 4,  4,  4,  4,  4, 4,  4, 4,
            4, 4, 4,  4,  4, 4,  4,  4,  4,  4, 4, 4, 4, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, 4,
        };

        constexpr std::array IW3_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x19289162u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true, .m_follows_depth_write = true},
            PassState{.m_bits_0 = 0x18129128u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_BLEND_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, -1, -1, -1, -1, 3, -1, -1, -1, 0, 0,
        };

        constexpr std::array IW4_BLEND_PASSES{
            PassState{.m_bits_0 = 0x59289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x58129162u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true, .m_follows_depth_write = true},
            PassState{.m_bits_0 = 0x58129125u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_BLEND_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, 1, 1, 1, 1, 1, 1, 1, 1,  1,  1,  1,  1, 1,  1, 1,
            1,  1,  1,  1,  1, 1,  1,  1,  1,  1, 1, 1, 1, 2, 2, 2, -1, -1, -1, -1, 3, -1, 0, 0,
        };

        constexpr std::array IW3_AMBIENT_PASSES{
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127128u, .m_bits_1 = 0xe0040048u, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_AMBIENT_SLOTS{
            -1, 0, 1, 2, 2, -1, -1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, -1, -1, -1, -1, 4, -1, -1, -1, 2, 2,
        };

        constexpr std::array IW4_AMBIENT_PASSES{
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x58127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x58127122u, .m_bits_1 = 0xe0040048u, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_AMBIENT_SLOTS{
            -1, -1, 0, 1, 2, -1, -1, -1, -1, 2, 2, 2, 2, 2, 2, 2, 2,  2,  2,  2,  2, 2,  2, 2,
            2,  2,  2, 2, 2, 2,  2,  2,  2,  2, 2, 2, 2, 3, 3, 3, -1, -1, -1, -1, 4, -1, 2, 2,
        };

        constexpr std::array IW4_AMBIENT_NOCAST_PASSES{
            PassState{.m_bits_0 = 0x58127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x58127122u, .m_bits_1 = 0xe0040048u, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_AMBIENT_NOCAST_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,  0,  0, 0,  0, 0,
            0,  0,  0,  0,  0, 0,  0,  0,  0,  0, 0, 0, 0, 1, 1, 1, -1, -1, -1, -1, 2, -1, 0, 0,
        };

        constexpr std::array WORLD_SHADOW_CASTER_PASSES{
            PassState{.m_bits_0 = 0x00124812u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_SHADOW_CASTER_SLOTS{
            -1, -1, 0, 1, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2, 2, -1, -1, 3, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_SHADOW_CASTER_SLOTS{
            -1, -1, 0,  1,  2,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 3,  -1, -1, -1,
        };

        constexpr std::array SHADOW_CASTER_ATEST_PASSES{
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_SHADOW_CASTER_SLOTS{
            -1, -1, 0, 1, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1, 1, -1, -1, 2, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_SHADOW_CASTER_ATEST_SLOTS{
            -1, -1, 0,  1,  1,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2,  -1, -1, -1,
        };

        constexpr std::array IW3_UNLIT_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_UNLIT_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_UNLIT_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -1, 0, 0, -1, -1, 1, -1, -1, -1, -1, -1,
        };

        constexpr std::array IW4_UNLIT_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_UNLIT_BLEND_PASSES{
            PassState{.m_bits_0 = 0x59289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_WORLD_AMBIENT_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x1812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x1812b128u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_AMBIENT_SLOTS{
            -1, 0, 1, 2, 3, -1, -1, 3, 3, 3, 3, 3, 3, 3, -1, -1, -1, -1, -1, -1, -1, 4, 4, 4, -1, -1, -1, -1, 5, -1, -1, -1, 3, -1,
        };

        constexpr std::array IW4_WORLD_AMBIENT_PASSES{
            PassState{.m_bits_0 = 0x00127012u, .m_bits_1 = 0x0000003du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x18127012u, .m_bits_1 = 0x0000000du, .m_follows_cull = false},
            PassState{.m_bits_0 = 0x5812b012u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x5812b122u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_AMBIENT_SLOTS{
            -1, -1, 0,  1,  2,  -1, -1, -1, -1, 2,  2,  2,  2,  2, 2, 2, 2,  2,  2,  2,  2, 2,  2, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 3, 3, 3, -1, -1, -1, -1, 4, -1, 2, -1,
        };

        constexpr std::array IW3_TOOLS_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128928u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_TOOLS_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18128922u, .m_bits_1 = 0xe0040048u, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_TOOLS_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18129128u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_TOOLS_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x18129125u, .m_bits_1 = 0xe004004cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_TOOLS_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1, 1, -1, -1, -1, -1, -1, 2, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_TOOLS_SLOTS{
            -1, -1, -1, -1, 0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1,  1,  -1, -1, -1, -1, -1, 2,  -1, -1, -1,
        };

        constexpr std::array DEFAULT_PASSES{
            PassState{.m_bits_0 = 0x18124812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_DEFAULT_SLOTS{
            0, -1, -1, -1, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -1, 0, 0, -1, -1, 1, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_DEFAULT_SLOTS{
            0, -1, -1, -1, 0, -1, -1, -1, -1, 0, 0, 0, 0, 0,  0,  0,  0,  0,  0,  0,  0, 0,  0,  0,
            0, 0,  0,  0,  0, 0,  0,  0,  0,  0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 1, -1, -1, -1,
        };

        constexpr std::array IW3_UNLIT_ALPHATEST_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_UNLIT_REPLACE_PREPASS_PASSES{
            PassState{.m_bits_0 = 0x00128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_UNLIT_PREPASS_SLOTS{
            0, 1, -1, -1, 2, -1, -1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, -1, -1, -1, 2, 2, -1, -1, 3, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_UNLIT_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, 0, 0, 0, 0, 0,  0,  0,  0,  0,  0,  0,  0, 0,  0,  0,
            0,  0,  0,  0,  0, 0,  0,  0,  0,  0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 1, -1, -1, -1,
        };

        constexpr std::array IW3_WORLD_UNLIT_MULTIPLY_PASSES{
            PassState{.m_bits_0 = 0x19288931u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_continues = true},
            PassState{.m_bits_0 = 0x18128922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_WORLD_UNLIT_MULTIPLY_PASSES{
            PassState{.m_bits_0 = 0x59288931u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_continues = true},
            PassState{.m_bits_0 = 0x58128922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true},
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_UNLIT_MULTIPLY_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -1, 0, 0, -1, -1, 2, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_UNLIT_MULTIPLY_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, 0, 0, 0, 0, 0,  0,  0,  0,  0,  0,  0,  0, 0,  0,  0,
            0,  0,  0,  0,  0, 0,  0,  0,  0,  0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 2, -1, -1, -1,
        };

        constexpr std::array IW3_UNLIT_ADD_PASSES{
            PassState{.m_bits_0 = 0x18128922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_UNLIT_ADD_PASSES{
            PassState{.m_bits_0 = 0x59218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_WORLD_UNLIT_BLEND_ADD_PASSES{
            PassState{.m_bits_0 = 0x19288922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_WORLD_UNLIT_BLEND_ADD_PASSES{
            PassState{.m_bits_0 = 0x59288922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_UNLIT_SCREEN_PASSES{
            PassState{.m_bits_0 = 0x1812892au, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_UNLIT_SCREEN_PASSES{
            PassState{.m_bits_0 = 0x5921892au, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array WORLD_UNLIT_DISTFALLOFF_PASSES{
            PassState{.m_bits_0 = 0x19288939u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_WORLD_SKY_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_WORLD_SKY_PASSES{
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_WORLD_WATER_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_WORLD_WATER_BLEND_PASSES{
            PassState{.m_bits_0 = 0x59289165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW3_WORLD_WATER_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array IW4_WORLD_WATER_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_WORLD_WATER_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 1, -1, -1, -1, 0, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_WORLD_WATER_SLOTS{
            -1, -1, -1, -1, 0, -1, -1, -1, -1, 0, 0, 0, 0, 0,  0,  0,  0,  0,  0,  0,  0, 0,  0, 0,
            0,  0,  0,  0,  0, 0,  0,  0,  0,  0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, 1, -1, 0, -1,
        };

        constexpr std::array REFLEX_SIGHT_PASSES{
            PassState{.m_bits_0 = 0x19288962u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true },
            PassState{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false},
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_REFLEX_SIGHT_SLOTS{
            -1, -1, -1, -1, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, -1, -1, 1, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_REFLEX_SIGHT_SLOTS{
            -1, -1, -1, -1, 0,  0,  0,  0,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1,  -1, -1, -1,
        };

        constexpr LitStateRules IW3_LIT_RULES{.m_slots = IW3_LIT_SLOTS, .m_passes = IW3_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_LIT_RULES{.m_slots = IW4_LIT_SLOTS, .m_passes = IW4_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_LIT_RULES{.m_slots = IW3_WORLD_LIT_SLOTS, .m_passes = IW3_WORLD_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_LIT_RULES{.m_slots = IW4_WORLD_LIT_SLOTS, .m_passes = IW4_WORLD_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_LIT_NOCAST_RULES{.m_slots = IW4_WORLD_LIT_NOCAST_SLOTS, .m_passes = IW4_WORLD_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_ALPHA_TESTED_RULES{
            .m_slots = IW3_WORLD_ALPHA_TESTED_SLOTS, .m_passes = IW3_WORLD_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_ALPHA_TESTED_RULES{
            .m_slots = IW4_WORLD_ALPHA_TESTED_SLOTS, .m_passes = IW4_WORLD_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_LIT_NOCAST_RULES{.m_slots = IW4_LIT_NOCAST_SLOTS, .m_passes = IW4_LIT_PASSES, .m_culls = BOTH_CULLS};
        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_FLAG_SLOTS{
            -1, -1, -1, -1, 4, -1, -1, 4, 4, 4, 4, 4, 4, 4, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, -1, -1, 4, 4,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_FLAG_SLOTS{
            -1, -1, 2,  3,  4,  -1, -1, -1, -1, 4,  4,  4,  4,  4, 4, 4, 4,  4,  4,  4,  4, 4,  4, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 5, 5, 5, -1, -1, -1, -1, 6, -1, 4, 4,
        };

        constexpr LitStateRules IW3_FLAG_RULES{.m_slots = IW3_FLAG_SLOTS, .m_passes = IW3_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_FLAG_RULES{.m_slots = IW4_FLAG_SLOTS, .m_passes = IW4_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_ALPHA_TESTED_RULES{.m_slots = IW3_ALPHA_TESTED_SLOTS, .m_passes = IW3_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_ALPHA_TESTED_RULES{.m_slots = IW4_ALPHA_TESTED_SLOTS, .m_passes = IW4_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_ALPHA_TESTED_NOCAST_RULES{
            .m_slots = IW4_ALPHA_TESTED_NOCAST_SLOTS, .m_passes = IW4_ALPHA_TESTED_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_BLEND_RULES{.m_slots = IW3_BLEND_SLOTS, .m_passes = IW3_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_BLEND_RULES{.m_slots = IW4_BLEND_SLOTS, .m_passes = IW4_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_BLEND_RULES{.m_slots = IW3_WORLD_BLEND_SLOTS, .m_passes = IW3_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_BLEND_RULES{.m_slots = IW4_WORLD_BLEND_SLOTS, .m_passes = IW4_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_ADD_RULES{.m_slots = IW3_WORLD_ADD_SLOTS, .m_passes = IW3_WORLD_ADD_PASSES, .m_culls = BACK_CULL};
        constexpr LitStateRules IW4_WORLD_ADD_RULES{.m_slots = IW4_WORLD_ADD_SLOTS, .m_passes = IW4_WORLD_ADD_PASSES, .m_culls = BACK_CULL};
        constexpr LitStateRules IW3_WORLD_SHADOW_CASTER_RULES{
            .m_slots = IW3_WORLD_SHADOW_CASTER_SLOTS, .m_passes = WORLD_SHADOW_CASTER_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW4_WORLD_SHADOW_CASTER_RULES{
            .m_slots = IW4_WORLD_SHADOW_CASTER_SLOTS, .m_passes = WORLD_SHADOW_CASTER_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW3_SHADOW_CASTER_RULES{.m_slots = IW3_SHADOW_CASTER_SLOTS, .m_passes = SHADOW_CASTER_ATEST_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW4_SHADOW_CASTER_ATEST_RULES{
            .m_slots = IW4_SHADOW_CASTER_ATEST_SLOTS, .m_passes = SHADOW_CASTER_ATEST_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW3_AMBIENT_RULES{.m_slots = IW3_AMBIENT_SLOTS, .m_passes = IW3_AMBIENT_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW4_AMBIENT_RULES{.m_slots = IW4_AMBIENT_SLOTS, .m_passes = IW4_AMBIENT_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW4_AMBIENT_NOCAST_RULES{.m_slots = IW4_AMBIENT_NOCAST_SLOTS, .m_passes = IW4_AMBIENT_NOCAST_PASSES, .m_culls = NO_CULL};
        constexpr LitStateRules IW3_UNLIT_REPLACE_RULES{.m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_UNLIT_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_UNLIT_BLEND_RULES{.m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_UNLIT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_UNLIT_REPLACE_RULES{.m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_UNLIT_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_UNLIT_BLEND_RULES{.m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_UNLIT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_AMBIENT_RULES{.m_slots = IW3_WORLD_AMBIENT_SLOTS, .m_passes = IW3_WORLD_AMBIENT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_AMBIENT_RULES{.m_slots = IW4_WORLD_AMBIENT_SLOTS, .m_passes = IW4_WORLD_AMBIENT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_TOOLS_RULES{.m_slots = IW3_TOOLS_SLOTS, .m_passes = IW3_TOOLS_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_TOOLS_RULES{.m_slots = IW4_TOOLS_SLOTS, .m_passes = IW4_TOOLS_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_TOOLS_BLEND_RULES{.m_slots = IW3_TOOLS_SLOTS, .m_passes = IW3_TOOLS_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_TOOLS_BLEND_RULES{.m_slots = IW4_TOOLS_SLOTS, .m_passes = IW4_TOOLS_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_DEFAULT_RULES{.m_slots = IW3_DEFAULT_SLOTS, .m_passes = DEFAULT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_DEFAULT_RULES{.m_slots = IW4_DEFAULT_SLOTS, .m_passes = DEFAULT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_UNLIT_ALPHATEST_RULES{.m_slots = IW3_UNLIT_PREPASS_SLOTS, .m_passes = IW3_UNLIT_ALPHATEST_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_UNLIT_REPLACE_PREPASS_RULES{
            .m_slots = IW3_UNLIT_PREPASS_SLOTS, .m_passes = IW3_UNLIT_REPLACE_PREPASS_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_UNLIT_MULTIPLY_RULES{
            .m_slots = IW3_WORLD_UNLIT_MULTIPLY_SLOTS, .m_passes = IW3_WORLD_UNLIT_MULTIPLY_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_UNLIT_MULTIPLY_RULES{
            .m_slots = IW4_WORLD_UNLIT_MULTIPLY_SLOTS, .m_passes = IW4_WORLD_UNLIT_MULTIPLY_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_UNLIT_ADD_RULES{.m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_UNLIT_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_UNLIT_ADD_RULES{.m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_UNLIT_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_UNLIT_BLEND_ADD_RULES{
            .m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_WORLD_UNLIT_BLEND_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_UNLIT_BLEND_ADD_RULES{
            .m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_WORLD_UNLIT_BLEND_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_UNLIT_SCREEN_RULES{.m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_UNLIT_SCREEN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_UNLIT_SCREEN_RULES{.m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_UNLIT_SCREEN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_UNLIT_DISTFALLOFF_RULES{
            .m_slots = IW3_UNLIT_SLOTS, .m_passes = WORLD_UNLIT_DISTFALLOFF_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_UNLIT_DISTFALLOFF_RULES{
            .m_slots = IW4_UNLIT_SLOTS, .m_passes = WORLD_UNLIT_DISTFALLOFF_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_SKY_RULES{.m_slots = IW3_UNLIT_SLOTS, .m_passes = IW3_WORLD_SKY_PASSES, .m_culls = BACK_CULL};
        constexpr LitStateRules IW4_WORLD_SKY_RULES{.m_slots = IW4_UNLIT_SLOTS, .m_passes = IW4_WORLD_SKY_PASSES, .m_culls = BACK_CULL};
        constexpr LitStateRules IW3_WORLD_WATER_BLEND_RULES{.m_slots = IW3_WORLD_WATER_SLOTS, .m_passes = IW3_WORLD_WATER_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_WATER_BLEND_RULES{.m_slots = IW4_WORLD_WATER_SLOTS, .m_passes = IW4_WORLD_WATER_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_WORLD_WATER_REPLACE_RULES{
            .m_slots = IW3_WORLD_WATER_SLOTS, .m_passes = IW3_WORLD_WATER_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_WATER_REPLACE_RULES{
            .m_slots = IW4_WORLD_WATER_SLOTS, .m_passes = IW4_WORLD_WATER_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_REFLEX_SIGHT_RULES{.m_slots = IW3_REFLEX_SIGHT_SLOTS, .m_passes = REFLEX_SIGHT_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_REFLEX_SIGHT_RULES{.m_slots = IW4_REFLEX_SIGHT_SLOTS, .m_passes = REFLEX_SIGHT_PASSES, .m_culls = BOTH_CULLS};

        constexpr std::array WORLD_SKY_SORTS{LitSort::SKY};

        constexpr std::array OPAQUE_SORTS{LitSort::OPAQUE,
                                          LitSort::DECAL_BOTTOM_1,
                                          LitSort::DECAL_BOTTOM_2,
                                          LitSort::DECAL_BOTTOM_3,
                                          LitSort::STATIC_DECAL,
                                          LitSort::DECAL_MIDDLE_1,
                                          LitSort::DECAL_MIDDLE_2,
                                          LitSort::DECAL_MIDDLE_3,
                                          LitSort::WEAPON_IMPACT,
                                          LitSort::DECAL_TOP_1,
                                          LitSort::DECAL_TOP_2,
                                          LitSort::DECAL_TOP_3};
        constexpr std::array WORLD_REPLACE_SORTS{LitSort::OPAQUE,
                                                 LitSort::WINDOW_INSIDE,
                                                 LitSort::DECAL_BOTTOM_1,
                                                 LitSort::DECAL_BOTTOM_2,
                                                 LitSort::DECAL_BOTTOM_3,
                                                 LitSort::STATIC_DECAL,
                                                 LitSort::DECAL_MIDDLE_1,
                                                 LitSort::DECAL_MIDDLE_2,
                                                 LitSort::DECAL_MIDDLE_3,
                                                 LitSort::WEAPON_IMPACT,
                                                 LitSort::DECAL_TOP_1,
                                                 LitSort::DECAL_TOP_2,
                                                 LitSort::DECAL_TOP_3};
        constexpr std::array WORLD_ADD_SORTS{LitSort::BLEND_ADDITIVE};
        constexpr std::array NO_CAMERA_WORLD_SORTS{LitSort::NO_CAMERA_WORLD};
        constexpr std::array NO_CAMERA_MODEL_SORTS{LitSort::NO_CAMERA_MODEL};
        constexpr std::array TOOLS_BLEND_SORTS{LitSort::EFFECT_BLEND_ADDITIVE};
        constexpr std::array AMBIENT_SORTS{LitSort::OPAQUE_AMBIENT,
                                           LitSort::DECAL_BOTTOM_1,
                                           LitSort::DECAL_BOTTOM_2,
                                           LitSort::DECAL_BOTTOM_3,
                                           LitSort::STATIC_DECAL,
                                           LitSort::DECAL_MIDDLE_1,
                                           LitSort::DECAL_MIDDLE_2,
                                           LitSort::DECAL_MIDDLE_3,
                                           LitSort::WEAPON_IMPACT,
                                           LitSort::DECAL_TOP_1,
                                           LitSort::DECAL_TOP_2,
                                           LitSort::DECAL_TOP_3};
        constexpr std::array BLEND_SORTS{LitSort::BLEND_ADDITIVE,
                                         LitSort::WINDOW_INSIDE,
                                         LitSort::WINDOW_OUTSIDE,
                                         LitSort::VIEWMODEL_LIT,
                                         LitSort::DECAL_BOTTOM_1,
                                         LitSort::DECAL_BOTTOM_2,
                                         LitSort::DECAL_BOTTOM_3,
                                         LitSort::STATIC_DECAL,
                                         LitSort::DECAL_MIDDLE_1,
                                         LitSort::DECAL_MIDDLE_2,
                                         LitSort::DECAL_MIDDLE_3,
                                         LitSort::WEAPON_IMPACT,
                                         LitSort::DECAL_TOP_1,
                                         LitSort::DECAL_TOP_2,
                                         LitSort::DECAL_TOP_3};
        constexpr std::array WORLD_WATER_BLEND_SORTS{LitSort::BLEND_ADDITIVE,
                                                     LitSort::TRANSPARENT_WATER,
                                                     LitSort::WINDOW_INSIDE,
                                                     LitSort::WINDOW_OUTSIDE,
                                                     LitSort::DECAL_BOTTOM_1,
                                                     LitSort::DECAL_BOTTOM_2,
                                                     LitSort::DECAL_BOTTOM_3,
                                                     LitSort::STATIC_DECAL,
                                                     LitSort::DECAL_MIDDLE_1,
                                                     LitSort::DECAL_MIDDLE_2,
                                                     LitSort::DECAL_MIDDLE_3,
                                                     LitSort::WEAPON_IMPACT,
                                                     LitSort::DECAL_TOP_1,
                                                     LitSort::DECAL_TOP_2,
                                                     LitSort::DECAL_TOP_3};
        constexpr std::array UNLIT_BLEND_SORTS{LitSort::BLEND_ADDITIVE,
                                               LitSort::VIEWMODEL_LIT,
                                               LitSort::DECAL_BOTTOM_1,
                                               LitSort::DECAL_BOTTOM_2,
                                               LitSort::DECAL_BOTTOM_3,
                                               LitSort::STATIC_DECAL,
                                               LitSort::DECAL_MIDDLE_1,
                                               LitSort::DECAL_MIDDLE_2,
                                               LitSort::DECAL_MIDDLE_3,
                                               LitSort::WEAPON_IMPACT,
                                               LitSort::DECAL_TOP_1,
                                               LitSort::DECAL_TOP_2,
                                               LitSort::DECAL_TOP_3};
        constexpr std::array REFLEX_SIGHT_SORTS{LitSort::VIEWMODEL_EFFECT};
        constexpr std::array WORLD_UNLIT_DISTFALLOFF_SORTS{LitSort::BLEND_ADDITIVE};
        constexpr std::array WORLD_UNLIT_MULTIPLY_SORTS{LitSort::MULTIPLICATIVE,
                                                        LitSort::BLEND_ADDITIVE,
                                                        LitSort::DECAL_BOTTOM_1,
                                                        LitSort::DECAL_BOTTOM_2,
                                                        LitSort::DECAL_BOTTOM_3,
                                                        LitSort::STATIC_DECAL,
                                                        LitSort::DECAL_MIDDLE_1,
                                                        LitSort::DECAL_MIDDLE_2,
                                                        LitSort::DECAL_MIDDLE_3,
                                                        LitSort::WEAPON_IMPACT,
                                                        LitSort::DECAL_TOP_1,
                                                        LitSort::DECAL_TOP_2,
                                                        LitSort::DECAL_TOP_3};
        constexpr std::array WORLD_UNLIT_EFFECT_SORTS{LitSort::BLEND_ADDITIVE,
                                                      LitSort::DECAL_BOTTOM_1,
                                                      LitSort::DECAL_BOTTOM_2,
                                                      LitSort::DECAL_BOTTOM_3,
                                                      LitSort::STATIC_DECAL,
                                                      LitSort::DECAL_MIDDLE_1,
                                                      LitSort::DECAL_MIDDLE_2,
                                                      LitSort::DECAL_MIDDLE_3,
                                                      LitSort::WEAPON_IMPACT,
                                                      LitSort::DECAL_TOP_1,
                                                      LitSort::DECAL_TOP_2,
                                                      LitSort::DECAL_TOP_3};

        constexpr LitFamily Lit(const char* iw3Techset,
                                const char* iw4Techset,
                                const bool specular,
                                const bool detail,
                                const LitAlphaTest alphaTest,
                                const LitBlend blend,
                                const bool shadow,
                                const unsigned char iw3GameFlags,
                                const unsigned char iw4GameFlags,
                                const std::span<const LitSort> sorts,
                                const LitStateRules& iw3Rules,
                                const LitStateRules& iw4Rules,
                                const std::span<const char* const> iw3Digests,
                                const std::span<const char* const> iw4Digests)
        {
            return LitFamily{
                .m_iw3_techset = iw3Techset,
                .m_iw4_techset = iw4Techset,
                .m_shading = LitShading::LIT,
                .m_geometry = LitGeometry::MODEL,
                .m_normal = true,
                .m_specular = specular,
                .m_detail = detail,
                .m_tint = true,
                .m_iw3_detail_semantic = IW3_DETAIL_MAP_SEMANTIC,
                .m_iw4_detail_semantic = IW4_DETAIL_MAP_SEMANTIC,
                .m_alpha_test = alphaTest,
                .m_blend = blend,
                .m_shadow = shadow,
                .m_iw3_game_flags = iw3GameFlags,
                .m_iw4_game_flags = iw4GameFlags,
                .m_coverage_channel = ALPHA_CHANNEL,
                .m_sorts = sorts,
                .m_iw3_rules = &iw3Rules,
                .m_iw4_rules = &iw4Rules,
                .m_iw3_digests = iw3Digests,
                .m_iw4_digests = iw4Digests,
                .m_sun_fog = true,
            };
        }

        constexpr LitFamily Opaque(const char* techset,
                                   const bool specular,
                                   const bool detail,
                                   const std::span<const char* const> iw3Digests,
                                   const std::span<const char* const> iw4Digests)
        {
            return Lit(techset,
                       techset,
                       specular,
                       detail,
                       LitAlphaTest::NONE,
                       LitBlend::REPLACE,
                       true,
                       0x50,
                       0x50,
                       OPAQUE_SORTS,
                       IW3_LIT_RULES,
                       IW4_LIT_RULES,
                       iw3Digests,
                       iw4Digests);
        }

        constexpr LitFamily ProbeExponent(LitFamily family)
        {
            family.m_from_iw4_only = true;
            return family;
        }

        constexpr LitFamily Skin(LitFamily family)
        {
            family.m_skin = true;
            return family;
        }

        constexpr LitFamily
            AlphaTested(const char* techset, const bool specular, const std::span<const char* const> iw3Digests, const std::span<const char* const> iw4Digests)
        {
            return Lit(techset,
                       techset,
                       specular,
                       false,
                       LitAlphaTest::GE128,
                       LitBlend::REPLACE,
                       true,
                       0x50,
                       0x90,
                       OPAQUE_SORTS,
                       IW3_ALPHA_TESTED_RULES,
                       IW4_ALPHA_TESTED_RULES,
                       iw3Digests,
                       iw4Digests);
        }

        constexpr LitFamily
            Blended(const char* techset, const bool specular, const std::span<const char* const> iw3Digests, const std::span<const char* const> iw4Digests)
        {
            return Lit(techset,
                       techset,
                       specular,
                       false,
                       LitAlphaTest::NONE,
                       LitBlend::BLEND,
                       false,
                       0x10,
                       0x10,
                       BLEND_SORTS,
                       IW3_BLEND_RULES,
                       IW4_BLEND_RULES,
                       iw3Digests,
                       iw4Digests);
        }

        constexpr LitFamily Unlit(const char* iw3Techset,
                                  const char* iw4Techset,
                                  const LitBlend blend,
                                  const std::span<const LitSort> sorts,
                                  const LitStateRules& iw3Rules,
                                  const LitStateRules& iw4Rules,
                                  const std::span<const char* const> iw3Digests,
                                  const std::span<const char* const> iw4Digests)
        {
            auto family =
                Lit(iw3Techset, iw4Techset, false, false, LitAlphaTest::NONE, blend, false, 0x00, 0x00, sorts, iw3Rules, iw4Rules, iw3Digests, iw4Digests);
            family.m_shading = LitShading::UNLIT;
            family.m_normal = false;
            return family;
        }

        constexpr LitFamily Unlit(const char* iw4Techset,
                                  const LitBlend blend,
                                  const std::span<const LitSort> sorts,
                                  const LitStateRules& iw3Rules,
                                  const LitStateRules& iw4Rules,
                                  const std::span<const char* const> iw4Digests)
        {
            return Unlit("mc_unlit", iw4Techset, blend, sorts, iw3Rules, iw4Rules, IW3_UNLIT_DIGESTS, iw4Digests);
        }

        constexpr LitFamily UnlitNofog(LitFamily family)
        {
            family.m_sun_fog = false;
            return family;
        }

        constexpr LitFamily AlphaTestedUnlit(LitFamily family)
        {
            family.m_alpha_test = LitAlphaTest::GE128;
            return family;
        }

        constexpr LitFamily UnlitAdd()
        {
            auto family = Lit("mc_unlit_add",
                              "mc_unlit_add_lin",
                              false,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::ADD,
                              false,
                              0x00,
                              0x00,
                              UNLIT_BLEND_SORTS,
                              IW3_UNLIT_ADD_RULES,
                              IW4_UNLIT_ADD_RULES,
                              IW3_UNLIT_ADD_DIGESTS,
                              IW4_UNLIT_ADD_LIN_DIGESTS);
            family.m_shading = LitShading::UNLIT;
            family.m_normal = false;
            family.m_sun_fog = false;
            return family;
        }

        constexpr LitFamily Ambient(const char* iw4Techset, const bool shadow, const LitStateRules& iw4Rules, const std::span<const char* const> iw4Digests)
        {
            auto family = Lit("mc_ambient_t0c0",
                              iw4Techset,
                              false,
                              false,
                              LitAlphaTest::GE128,
                              LitBlend::REPLACE,
                              shadow,
                              shadow ? 0x40 : 0x00,
                              shadow ? 0x80 : 0x00,
                              AMBIENT_SORTS,
                              IW3_AMBIENT_RULES,
                              iw4Rules,
                              IW3_AMBIENT_T0C0_DIGESTS,
                              iw4Digests);
            family.m_shading = LitShading::AMBIENT;
            return family;
        }

        constexpr LitFamily Flag()
        {
            auto family = Lit("mc_l_sm_flag_t0c0n0s0",
                              "mc_l_sm_flag_t0c0n0s0",
                              true,
                              false,
                              LitAlphaTest::GE128,
                              LitBlend::REPLACE,
                              false,
                              0x10,
                              0x10,
                              OPAQUE_SORTS,
                              IW3_FLAG_RULES,
                              IW4_FLAG_RULES,
                              IW3_FLAG_T0C0N0S0_DIGESTS,
                              IW4_FLAG_T0C0N0S0_DIGESTS);
            family.m_flag = true;
            return family;
        }

        constexpr LitFamily ShadowCaster()
        {
            auto family = Lit("mc_shadowcaster",
                              "mc_shadowcaster_atest",
                              false,
                              false,
                              LitAlphaTest::GE128,
                              LitBlend::REPLACE,
                              true,
                              0x40,
                              0x80,
                              NO_CAMERA_MODEL_SORTS,
                              IW3_SHADOW_CASTER_RULES,
                              IW4_SHADOW_CASTER_ATEST_RULES,
                              IW3_SHADOW_CASTER_DIGESTS,
                              IW4_SHADOW_CASTER_ATEST_DIGESTS);
            family.m_shading = LitShading::SHADOW_CASTER;
            family.m_normal = false;
            family.m_tint = false;
            family.m_sun_fog = false;
            return family;
        }

        constexpr LitFamily ReflexSight()
        {
            auto family = Lit("mc_reflexsight",
                              "mc_reflexsight",
                              false,
                              true,
                              LitAlphaTest::NONE,
                              LitBlend::BLEND,
                              false,
                              0x00,
                              0x00,
                              REFLEX_SIGHT_SORTS,
                              IW3_REFLEX_SIGHT_RULES,
                              IW4_REFLEX_SIGHT_RULES,
                              IW3_REFLEX_SIGHT_DIGESTS,
                              IW4_REFLEX_SIGHT_DIGESTS);
            family.m_shading = LitShading::REFLEX_SIGHT;
            family.m_normal = false;
            family.m_tint = false;
            family.m_iw4_detail_semantic = IW3_DETAIL_MAP_SEMANTIC;
            family.m_coverage_channel = RED_CHANNEL;
            family.m_sun_fog = false;
            return family;
        }

        constexpr std::array LIT_MODEL_FAMILIES{
            Opaque("mc_l_sm_r0c0n0s0", true, false, IW3_R0C0N0S0_DIGESTS, IW4_R0C0N0S0_DIGESTS),
            Opaque("mc_l_sm_r0c0s0", true, false, IW3_R0C0S0_DIGESTS, IW4_R0C0S0_DIGESTS),
            Opaque("mc_l_sm_r0c0n0", false, false, IW3_R0C0N0_DIGESTS, IW4_R0C0N0_DIGESTS),
            Opaque("mc_l_sm_r0c0", false, false, IW3_R0C0_DIGESTS, IW4_R0C0_DIGESTS),
            Opaque("mc_l_sm_r0c0d0n0s0", true, true, IW3_R0C0D0N0S0_DIGESTS, IW4_R0C0D0N0S0_DIGESTS),
            Opaque("mc_l_sm_r0c0d0s0", true, true, IW3_R0C0D0S0_DIGESTS, IW4_R0C0D0S0_DIGESTS),
            Opaque("mc_l_sm_r0c0d0n0", false, true, IW3_R0C0D0N0_DIGESTS, IW4_R0C0D0N0_DIGESTS),
            Opaque("mc_l_sm_r0c0d0", false, true, IW3_R0C0D0_DIGESTS, IW4_R0C0D0_DIGESTS),
            Skin(Opaque("mc_l_sm_skin_r0c0n0s0", true, false, IW3_SKIN_R0C0N0S0_DIGESTS, IW4X_SKIN_R0C0N0S0_DIGESTS)),
            AlphaTested("mc_l_sm_t0c0n0s0", true, IW3_T0C0N0S0_DIGESTS, IW4_T0C0N0S0_DIGESTS),
            AlphaTested("mc_l_sm_t0c0s0", true, IW3_T0C0S0_DIGESTS, IW4_T0C0S0_DIGESTS),
            AlphaTested("mc_l_sm_t0c0n0", false, IW3_T0C0N0_DIGESTS, IW4_T0C0N0_DIGESTS),
            AlphaTested("mc_l_sm_t0c0", false, IW3_T0C0_DIGESTS, IW4_T0C0_DIGESTS),
            AlphaTested("mc_l_t0c0n0s0", true, IW3_NOSM_T0C0N0S0_DIGESTS, IW4_NOSM_T0C0N0S0_DIGESTS),
            Lit("mc_l_t0c0n0s0",
                "mc_l_t0c0n0s0",
                true,
                false,
                LitAlphaTest::GE128,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_ALPHA_TESTED_RULES,
                IW4_ALPHA_TESTED_RULES,
                IW3_NOSM_T0C0N0S0_DIGESTS,
                IW4_NOSM_T0C0N0S0_DIGESTS),
            Opaque("mc_l_r0c0n0s0", true, false, IW3_NOSM_R0C0N0S0_DIGESTS, IW4_NOSM_R0C0N0S0_DIGESTS),
            Opaque("mc_l_r0c0s0", true, false, IW3_NOSM_R0C0S0_DIGESTS, IW4_NOSM_R0C0S0_DIGESTS),
            Opaque("mc_l_r0c0n0", false, false, IW3_NOSM_R0C0N0_DIGESTS, IW4_NOSM_R0C0N0_DIGESTS),
            Opaque("mc_l_r0c0", false, false, IW3_NOSM_R0C0_DIGESTS, IW4_NOSM_R0C0_DIGESTS),
            AlphaTested("mc_l_t0c0n0", false, IW3_NOSM_T0C0N0_DIGESTS, IW4_NOSM_T0C0N0_DIGESTS),
            AlphaTested("mc_l_t0c0s0", true, IW3_NOSM_T0C0S0_DIGESTS, IW4_NOSM_T0C0S0_DIGESTS),
            AlphaTested("mc_l_t0c0", false, IW3_NOSM_T0C0_DIGESTS, IW4_NOSM_T0C0_DIGESTS),
            Blended("mc_l_sm_b0c0n0s0", true, IW3_B0C0N0S0_DIGESTS, IW4_B0C0N0S0_DIGESTS),
            Blended("mc_l_sm_b0c0s0", true, IW3_B0C0S0_DIGESTS, IW4_B0C0S0_DIGESTS),
            Blended("mc_l_sm_b0c0n0", false, IW3_B0C0N0_DIGESTS, IW4_B0C0N0_DIGESTS),
            Blended("mc_l_sm_b0c0", false, IW3_B0C0_DIGESTS, IW4_B0C0_DIGESTS),
            Lit("mc_l_sm_r0c0n0s0",
                "mc_l_sm_r0c0n0s0_nocast",
                true,
                false,
                LitAlphaTest::NONE,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_LIT_RULES,
                IW4_LIT_NOCAST_RULES,
                IW3_R0C0N0S0_DIGESTS,
                IW4_R0C0N0S0_NOCAST_DIGESTS),
            Lit("mc_l_sm_r0c0",
                "mc_l_sm_r0c0_nocast",
                false,
                false,
                LitAlphaTest::NONE,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_LIT_RULES,
                IW4_LIT_NOCAST_RULES,
                IW3_R0C0_DIGESTS,
                IW4_R0C0_NOCAST_DIGESTS),
            Lit("mc_l_sm_t0c0n0s0",
                "mc_l_sm_t0c0n0s0_nocast",
                true,
                false,
                LitAlphaTest::GE128,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_ALPHA_TESTED_RULES,
                IW4_ALPHA_TESTED_NOCAST_RULES,
                IW3_T0C0N0S0_DIGESTS,
                IW4_T0C0N0S0_NOCAST_DIGESTS),
            Lit("mc_l_sm_t0c0s0",
                "mc_l_sm_t0c0s0_nocast",
                true,
                false,
                LitAlphaTest::GE128,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_ALPHA_TESTED_RULES,
                IW4_ALPHA_TESTED_NOCAST_RULES,
                IW3_T0C0S0_DIGESTS,
                IW4_T0C0S0_NOCAST_DIGESTS),
            Lit("mc_l_sm_t0c0",
                "mc_l_sm_t0c0_nocast",
                false,
                false,
                LitAlphaTest::GE128,
                LitBlend::REPLACE,
                false,
                0x10,
                0x10,
                OPAQUE_SORTS,
                IW3_ALPHA_TESTED_RULES,
                IW4_ALPHA_TESTED_NOCAST_RULES,
                IW3_T0C0_DIGESTS,
                IW4_T0C0_NOCAST_DIGESTS),
            Ambient("mc_ambient_t0c0", true, IW4_AMBIENT_RULES, IW4_AMBIENT_T0C0_DIGESTS),
            Ambient("mc_ambient_t0c0_nocast", false, IW4_AMBIENT_NOCAST_RULES, IW4_AMBIENT_T0C0_NOCAST_DIGESTS),
            Unlit("mc_unlit_replace_lin_nocast",
                  LitBlend::REPLACE,
                  OPAQUE_SORTS,
                  IW3_UNLIT_REPLACE_RULES,
                  IW4_UNLIT_REPLACE_RULES,
                  IW4_UNLIT_REPLACE_LIN_NOCAST_DIGESTS),
            Unlit("mc_unlit_blend_lin", LitBlend::BLEND, UNLIT_BLEND_SORTS, IW3_UNLIT_BLEND_RULES, IW4_UNLIT_BLEND_RULES, IW4_UNLIT_BLEND_LIN_DIGESTS),
            UnlitNofog(Unlit("mc_unlit_nofog",
                             "mc_unlit_nofog",
                             LitBlend::REPLACE,
                             OPAQUE_SORTS,
                             IW3_UNLIT_REPLACE_RULES,
                             IW4_UNLIT_REPLACE_RULES,
                             IW3_UNLIT_NOFOG_DIGESTS,
                             IW4_UNLIT_NOFOG_DIGESTS)),
            UnlitNofog(Unlit("mc_unlit_nofog",
                             "mc_unlit_nofog",
                             LitBlend::BLEND,
                             UNLIT_BLEND_SORTS,
                             IW3_UNLIT_BLEND_RULES,
                             IW4_UNLIT_BLEND_RULES,
                             IW3_UNLIT_NOFOG_DIGESTS,
                             IW4_UNLIT_NOFOG_DIGESTS)),
            Unlit("mc_unlit_replace",
                  "mc_unlit_replace_lin_nocast",
                  LitBlend::REPLACE,
                  OPAQUE_SORTS,
                  IW3_UNLIT_REPLACE_PREPASS_RULES,
                  IW4_UNLIT_REPLACE_RULES,
                  IW3_UNLIT_REPLACE_DIGESTS,
                  IW4_UNLIT_REPLACE_LIN_NOCAST_DIGESTS),
            AlphaTestedUnlit(Unlit("mc_unlit_alphatest",
                                   "mc_unlit_replace_lin_nocast",
                                   LitBlend::REPLACE,
                                   OPAQUE_SORTS,
                                   IW3_UNLIT_ALPHATEST_RULES,
                                   IW4_UNLIT_REPLACE_RULES,
                                   IW3_UNLIT_ALPHATEST_DIGESTS,
                                   IW4_UNLIT_REPLACE_LIN_NOCAST_DIGESTS)),
            Unlit("mc_unlit_multiply",
                  "mc_unlit_multiply_lin",
                  LitBlend::MULTIPLY,
                  WORLD_UNLIT_MULTIPLY_SORTS,
                  IW3_WORLD_UNLIT_MULTIPLY_RULES,
                  IW4_WORLD_UNLIT_MULTIPLY_RULES,
                  IW3_UNLIT_MULTIPLY_DIGESTS,
                  IW4_UNLIT_MULTIPLY_LIN_DIGESTS),
            UnlitAdd(),
            ReflexSight(),
            ShadowCaster(),
            Flag(),
            ProbeExponent(Lit("mc_l_sm_r0c0n0s0",
                              "mc_l_sm_r0c0n0s0p0",
                              true,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0N0S0_DIGESTS,
                              IW4_R0C0N0S0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0s0",
                              "mc_l_sm_r0c0s0p0",
                              true,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0S0_DIGESTS,
                              IW4_R0C0S0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0n0",
                              "mc_l_sm_r0c0n0p0",
                              false,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0N0_DIGESTS,
                              IW4_R0C0N0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0",
                              "mc_l_sm_r0c0p0",
                              false,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0_DIGESTS,
                              IW4_R0C0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0d0n0s0",
                              "mc_l_sm_r0c0d0n0s0p0",
                              true,
                              true,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0D0N0S0_DIGESTS,
                              IW4_R0C0D0N0S0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0d0s0",
                              "mc_l_sm_r0c0d0s0p0",
                              true,
                              true,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0D0S0_DIGESTS,
                              IW4_R0C0D0S0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0d0n0",
                              "mc_l_sm_r0c0d0n0p0",
                              false,
                              true,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0D0N0_DIGESTS,
                              IW4_R0C0D0N0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0d0",
                              "mc_l_sm_r0c0d0p0",
                              false,
                              true,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              true,
                              0x50,
                              0x50,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_RULES,
                              IW3_R0C0D0_DIGESTS,
                              IW4_R0C0D0P0_DIGESTS)),
            ProbeExponent(Lit("mc_l_sm_r0c0",
                              "mc_l_sm_r0c0p0_nocast",
                              false,
                              false,
                              LitAlphaTest::NONE,
                              LitBlend::REPLACE,
                              false,
                              0x10,
                              0x10,
                              OPAQUE_SORTS,
                              IW3_LIT_RULES,
                              IW4_LIT_NOCAST_RULES,
                              IW3_R0C0_DIGESTS,
                              IW4_R0C0P0_NOCAST_DIGESTS)),
        };

        constexpr LitFamily UnreadFeather(const LitFamily& family)
        {
            auto unread = family;
            unread.m_unread_feather = true;
            return unread;
        }

        constexpr LitFamily Untinted(const LitFamily& family)
        {
            auto untinted = family;
            untinted.m_tint = false;
            return untinted;
        }

        constexpr LitFamily World(const LitFamily& family)
        {
            auto world = family;
            world.m_geometry = LitGeometry::WORLD;
            return world;
        }

        constexpr LitFamily WorldOpaque(const char* techset,
                                        const bool specular,
                                        const bool detail,
                                        const std::span<const char* const> iw3Digests,
                                        const std::span<const char* const> iw4Digests)
        {
            return World(Lit(techset,
                             techset,
                             specular,
                             detail,
                             LitAlphaTest::NONE,
                             LitBlend::REPLACE,
                             true,
                             0x52,
                             0x52,
                             WORLD_REPLACE_SORTS,
                             IW3_WORLD_LIT_RULES,
                             IW4_WORLD_LIT_RULES,
                             iw3Digests,
                             iw4Digests));
        }

        constexpr LitFamily WorldNoCast(const char* iw3Techset,
                                        const char* iw4Techset,
                                        const bool specular,
                                        const std::span<const char* const> iw3Digests,
                                        const std::span<const char* const> iw4Digests)
        {
            return World(Lit(iw3Techset,
                             iw4Techset,
                             specular,
                             false,
                             LitAlphaTest::NONE,
                             LitBlend::REPLACE,
                             false,
                             0x12,
                             0x12,
                             WORLD_REPLACE_SORTS,
                             IW3_WORLD_LIT_RULES,
                             IW4_WORLD_LIT_NOCAST_RULES,
                             iw3Digests,
                             iw4Digests));
        }

        constexpr LitFamily WorldAlphaTested(const char* techset,
                                             const bool specular,
                                             const std::span<const char* const> iw3Digests,
                                             const std::span<const char* const> iw4Digests)
        {
            return World(Lit(techset,
                             techset,
                             specular,
                             false,
                             LitAlphaTest::GE128,
                             LitBlend::REPLACE,
                             true,
                             0x52,
                             0x92,
                             OPAQUE_SORTS,
                             IW3_WORLD_ALPHA_TESTED_RULES,
                             IW4_WORLD_ALPHA_TESTED_RULES,
                             iw3Digests,
                             iw4Digests));
        }

        constexpr LitFamily WorldBlended(const char* techset,
                                         const bool specular,
                                         const bool detail,
                                         const std::span<const char* const> iw3Digests,
                                         const std::span<const char* const> iw4Digests)
        {
            return World(Lit(techset,
                             techset,
                             specular,
                             detail,
                             LitAlphaTest::NONE,
                             LitBlend::BLEND,
                             false,
                             0x12,
                             0x12,
                             BLEND_SORTS,
                             IW3_WORLD_BLEND_RULES,
                             IW4_WORLD_BLEND_RULES,
                             iw3Digests,
                             iw4Digests));
        }

        constexpr LitFamily WorldAdditive(const char* techset, const std::span<const char* const> iw3Digests, const std::span<const char* const> iw4Digests)
        {
            auto family = World(Lit(techset,
                                    techset,
                                    false,
                                    false,
                                    LitAlphaTest::NONE,
                                    LitBlend::ADD,
                                    false,
                                    0x12,
                                    0x12,
                                    WORLD_ADD_SORTS,
                                    IW3_WORLD_ADD_RULES,
                                    IW4_WORLD_ADD_RULES,
                                    iw3Digests,
                                    iw4Digests));
            family.m_add_without_alpha = true;
            return family;
        }

        constexpr LitFamily WorldUnlit(const char* iw3Techset,
                                       const char* iw4Techset,
                                       const LitBlend blend,
                                       const std::span<const LitSort> sorts,
                                       const LitStateRules& iw3Rules,
                                       const LitStateRules& iw4Rules,
                                       const std::span<const char* const> iw3Digests,
                                       const std::span<const char* const> iw4Digests,
                                       const bool sunFog)
        {
            auto family = World(
                Lit(iw3Techset, iw4Techset, false, false, LitAlphaTest::NONE, blend, false, 0x00, 0x00, sorts, iw3Rules, iw4Rules, iw3Digests, iw4Digests));
            family.m_shading = LitShading::UNLIT;
            family.m_normal = false;
            family.m_sun_fog = sunFog;
            return family;
        }

        constexpr LitFamily WorldUnlitBlendAdd()
        {
            auto family = WorldUnlit("wc_unlit_blend",
                                     "wc_unlit_blend_lin",
                                     LitBlend::ADD,
                                     WORLD_UNLIT_EFFECT_SORTS,
                                     IW3_WORLD_UNLIT_BLEND_ADD_RULES,
                                     IW4_WORLD_UNLIT_BLEND_ADD_RULES,
                                     IW3_WORLD_UNLIT_DIGESTS,
                                     IW4_WORLD_UNLIT_LIN_DIGESTS,
                                     true);
            family.m_add_without_alpha = true;
            return family;
        }

        constexpr LitFamily Falloff(const LitFamily& family)
        {
            auto falloff = family;
            falloff.m_falloff = true;
            return falloff;
        }

        constexpr LitFamily WorldShadowCaster()
        {
            auto family = World(Lit("wc_shadowcaster",
                                    "wc_shadowcaster",
                                    false,
                                    false,
                                    LitAlphaTest::NONE,
                                    LitBlend::REPLACE,
                                    true,
                                    0x40,
                                    0x40,
                                    NO_CAMERA_WORLD_SORTS,
                                    IW3_WORLD_SHADOW_CASTER_RULES,
                                    IW4_WORLD_SHADOW_CASTER_RULES,
                                    IW3_WORLD_SHADOW_CASTER_DIGESTS,
                                    IW4_WORLD_SHADOW_CASTER_DIGESTS));
            family.m_shading = LitShading::SHADOW_CASTER;
            family.m_normal = false;
            family.m_tint = false;
            family.m_sun_fog = false;
            return family;
        }

        constexpr LitFamily WorldTools(const LitBlend blend, const std::span<const LitSort> sorts, const LitStateRules& iw3Rules, const LitStateRules& iw4Rules)
        {
            auto family = WorldUnlit("wc_tools", "wc_tools", blend, sorts, iw3Rules, iw4Rules, IW3_WORLD_TOOLS_DIGESTS, IW4_WORLD_TOOLS_DIGESTS, false);
            family.m_normal = true;
            family.m_unread_normal = true;
            return family;
        }

        constexpr LitFamily WorldAmbient()
        {
            auto family = World(Lit("wc_ambient_t0c0",
                                    "wc_ambient_t0c0",
                                    false,
                                    false,
                                    LitAlphaTest::GE128,
                                    LitBlend::REPLACE,
                                    true,
                                    0x40,
                                    0x80,
                                    AMBIENT_SORTS,
                                    IW3_WORLD_AMBIENT_RULES,
                                    IW4_WORLD_AMBIENT_RULES,
                                    IW3_WORLD_AMBIENT_T0C0_DIGESTS,
                                    IW4_WORLD_AMBIENT_T0C0_DIGESTS));
            family.m_shading = LitShading::AMBIENT;
            return family;
        }

        constexpr LitFamily WorldDefault()
        {
            auto family = WorldUnlit("wc_default",
                                     "wc_default",
                                     LitBlend::REPLACE,
                                     OPAQUE_SORTS,
                                     IW3_DEFAULT_RULES,
                                     IW4_DEFAULT_RULES,
                                     IW3_WORLD_DEFAULT_DIGESTS,
                                     IW4_WORLD_DEFAULT_DIGESTS,
                                     false);
            family.m_tint = false;
            return family;
        }

        constexpr LitFamily WorldUnlitDistFalloff()
        {
            auto family = WorldUnlit("wc_unlit_distfalloff",
                                     "wc_unlit_distfalloff_replace",
                                     LitBlend::MULTIPLY_2X,
                                     WORLD_UNLIT_DISTFALLOFF_SORTS,
                                     IW3_WORLD_UNLIT_DISTFALLOFF_RULES,
                                     IW4_WORLD_UNLIT_DISTFALLOFF_RULES,
                                     IW3_WORLD_UNLIT_DISTFALLOFF_DIGESTS,
                                     IW4_WORLD_UNLIT_DISTFALLOFF_REPLACE_DIGESTS,
                                     true);
            family.m_falloff = true;
            family.m_iw3_game_flags = 0x20;
            family.m_iw4_game_flags = 0x20;
            return family;
        }

        constexpr LitFamily WorldSky()
        {
            auto family = WorldUnlit("wc_sky",
                                     "wc_sky",
                                     LitBlend::REPLACE,
                                     WORLD_SKY_SORTS,
                                     IW3_WORLD_SKY_RULES,
                                     IW4_WORLD_SKY_RULES,
                                     IW3_WORLD_SKY_DIGESTS,
                                     IW4_WORLD_SKY_DIGESTS,
                                     false);
            family.m_shading = LitShading::SKY;
            family.m_tint = false;
            family.m_iw3_game_flags = SKY_GAME_FLAG;
            family.m_iw4_game_flags = SKY_GAME_FLAG;
            return family;
        }

        constexpr LitFamily WorldWater(const LitBlend blend, const std::span<const LitSort> sorts, const LitStateRules& iw3Rules, const LitStateRules& iw4Rules)
        {
            auto family = World(Lit("wc_water",
                                    "wc_water",
                                    false,
                                    false,
                                    LitAlphaTest::NONE,
                                    blend,
                                    false,
                                    0x10,
                                    0x10,
                                    sorts,
                                    iw3Rules,
                                    iw4Rules,
                                    IW3_WORLD_WATER_DIGESTS,
                                    IW4_WORLD_WATER_DIGESTS));
            family.m_shading = LitShading::WATER;
            family.m_tint = false;
            return family;
        }

        constexpr std::array LIT_WORLD_FAMILIES{
            WorldOpaque("wc_l_sm_r0c0n0s0", true, false, IW3_WORLD_R0C0N0S0_DIGESTS, IW4_WORLD_R0C0N0S0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0s0", true, false, IW3_WORLD_R0C0S0_DIGESTS, IW4_WORLD_R0C0S0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0n0", false, false, IW3_WORLD_R0C0N0_DIGESTS, IW4_WORLD_R0C0N0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0", false, false, IW3_WORLD_R0C0_DIGESTS, IW4_WORLD_R0C0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0d0n0s0", true, true, IW3_WORLD_R0C0D0N0S0_DIGESTS, IW4_WORLD_R0C0D0N0S0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0d0s0", true, true, IW3_WORLD_R0C0D0S0_DIGESTS, IW4_WORLD_R0C0D0S0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0d0n0", false, true, IW3_WORLD_R0C0D0N0_DIGESTS, IW4_WORLD_R0C0D0N0_DIGESTS),
            WorldOpaque("wc_l_sm_r0c0d0", false, true, IW3_WORLD_R0C0D0_DIGESTS, IW4_WORLD_R0C0D0_DIGESTS),
            WorldNoCast("wc_l_sm_r0c0n0s0", "wc_l_sm_r0c0n0s0_nocast", true, IW3_WORLD_R0C0N0S0_DIGESTS, IW4_WORLD_R0C0N0S0_NOCAST_DIGESTS),
            WorldNoCast("wc_l_sm_r0c0s0", "wc_l_sm_r0c0s0_nocast", true, IW3_WORLD_R0C0S0_DIGESTS, IW4_WORLD_R0C0S0_NOCAST_DIGESTS),
            WorldNoCast("wc_l_sm_r0c0n0", "wc_l_sm_r0c0n0_nocast", false, IW3_WORLD_R0C0N0_DIGESTS, IW4_WORLD_R0C0N0_NOCAST_DIGESTS),
            WorldNoCast("wc_l_sm_r0c0", "wc_l_sm_r0c0_nocast", false, IW3_WORLD_R0C0_DIGESTS, IW4_WORLD_R0C0_NOCAST_DIGESTS),
            WorldAlphaTested("wc_l_sm_t0c0n0s0", true, IW3_WORLD_T0C0N0S0_DIGESTS, IW4_WORLD_T0C0N0S0_DIGESTS),
            WorldAlphaTested("wc_l_sm_t0c0s0", true, IW3_WORLD_T0C0S0_DIGESTS, IW4_WORLD_T0C0S0_DIGESTS),
            WorldAlphaTested("wc_l_sm_t0c0n0", false, IW3_WORLD_T0C0N0_DIGESTS, IW4_WORLD_T0C0N0_DIGESTS),
            WorldAlphaTested("wc_l_sm_t0c0", false, IW3_WORLD_T0C0_DIGESTS, IW4_WORLD_T0C0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0n0s0", true, false, IW3_WORLD_B0C0N0S0_DIGESTS, IW4_WORLD_B0C0N0S0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0s0", true, false, IW3_WORLD_B0C0S0_DIGESTS, IW4_WORLD_B0C0S0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0n0", false, false, IW3_WORLD_B0C0N0_DIGESTS, IW4_WORLD_B0C0N0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0", false, false, IW3_WORLD_B0C0_DIGESTS, IW4_WORLD_B0C0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0d0n0s0", true, true, IW3_WORLD_B0C0D0N0S0_DIGESTS, IW4_WORLD_B0C0D0N0S0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0d0s0", true, true, IW3_WORLD_B0C0D0S0_DIGESTS, IW4_WORLD_B0C0D0S0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0d0n0", false, true, IW3_WORLD_B0C0D0N0_DIGESTS, IW4_WORLD_B0C0D0N0_DIGESTS),
            WorldBlended("wc_l_sm_b0c0d0", false, true, IW3_WORLD_B0C0D0_DIGESTS, IW4_WORLD_B0C0D0_DIGESTS),
            WorldAdditive("wc_l_sm_a0c0", IW3_WORLD_A0C0_DIGESTS, IW4_WORLD_A0C0_DIGESTS),
            WorldUnlit("wc_unlit_multiply",
                       "wc_unlit_multiply_lin",
                       LitBlend::MULTIPLY,
                       WORLD_UNLIT_MULTIPLY_SORTS,
                       IW3_WORLD_UNLIT_MULTIPLY_RULES,
                       IW4_WORLD_UNLIT_MULTIPLY_RULES,
                       IW3_WORLD_UNLIT_MULTIPLY_DIGESTS,
                       IW4_WORLD_UNLIT_MULTIPLY_LIN_DIGESTS,
                       true),
            Falloff(WorldUnlit("wc_unlit_falloff_add",
                               "wc_unlit_falloff_add_lin",
                               LitBlend::ADD,
                               WORLD_UNLIT_EFFECT_SORTS,
                               IW3_UNLIT_ADD_RULES,
                               IW4_UNLIT_ADD_RULES,
                               IW3_WORLD_UNLIT_FALLOFF_ADD_DIGESTS,
                               IW4_WORLD_UNLIT_FALLOFF_ADD_LIN_DIGESTS,
                               false)),
            Falloff(WorldUnlit("wc_unlit_falloff_add",
                               "wc_unlit_falloff_screen_lin",
                               LitBlend::SCREEN,
                               WORLD_UNLIT_EFFECT_SORTS,
                               IW3_UNLIT_SCREEN_RULES,
                               IW4_UNLIT_SCREEN_RULES,
                               IW3_WORLD_UNLIT_FALLOFF_ADD_DIGESTS,
                               IW4_WORLD_UNLIT_FALLOFF_SCREEN_LIN_DIGESTS,
                               false)),
            WorldUnlit("wc_unlit_add",
                       "wc_unlit_add_lin",
                       LitBlend::ADD,
                       WORLD_UNLIT_EFFECT_SORTS,
                       IW3_UNLIT_ADD_RULES,
                       IW4_UNLIT_ADD_RULES,
                       IW3_WORLD_UNLIT_ADD_DIGESTS,
                       IW4_WORLD_UNLIT_ADD_LIN_DIGESTS,
                       false),
            WorldUnlit("wc_unlit_add",
                       "wc_unlit_screen_lin",
                       LitBlend::SCREEN,
                       WORLD_UNLIT_EFFECT_SORTS,
                       IW3_UNLIT_SCREEN_RULES,
                       IW4_UNLIT_SCREEN_RULES,
                       IW3_WORLD_UNLIT_ADD_DIGESTS,
                       IW4_WORLD_UNLIT_SCREEN_LIN_DIGESTS,
                       false),
            WorldUnlit("wc_unlit",
                       "wc_unlit_replace_lin_nocast",
                       LitBlend::REPLACE,
                       OPAQUE_SORTS,
                       IW3_UNLIT_REPLACE_RULES,
                       IW4_UNLIT_REPLACE_RULES,
                       IW3_WORLD_UNLIT_DIGESTS,
                       IW4_WORLD_UNLIT_LIN_DIGESTS,
                       true),
            UnreadFeather(WorldUnlit("wc_unlit",
                                     "wc_unlit_blend_lin",
                                     LitBlend::BLEND,
                                     BLEND_SORTS,
                                     IW3_UNLIT_BLEND_RULES,
                                     IW4_UNLIT_BLEND_RULES,
                                     IW3_WORLD_UNLIT_DIGESTS,
                                     IW4_WORLD_UNLIT_LIN_DIGESTS,
                                     true)),
            WorldUnlitBlendAdd(),
            WorldUnlit("wc_unlit_nofog",
                       "wc_unlit_nofog",
                       LitBlend::REPLACE,
                       OPAQUE_SORTS,
                       IW3_UNLIT_REPLACE_RULES,
                       IW4_UNLIT_REPLACE_RULES,
                       IW3_WORLD_UNLIT_NOFOG_DIGESTS,
                       IW4_WORLD_UNLIT_NOFOG_DIGESTS,
                       false),
            UnreadFeather(WorldUnlit("wc_unlit_nofog",
                                     "wc_unlit_nofog",
                                     LitBlend::BLEND,
                                     BLEND_SORTS,
                                     IW3_UNLIT_BLEND_RULES,
                                     IW4_UNLIT_BLEND_RULES,
                                     IW3_WORLD_UNLIT_NOFOG_DIGESTS,
                                     IW4_WORLD_UNLIT_NOFOG_DIGESTS,
                                     false)),
            AlphaTestedUnlit(WorldUnlit("wc_unlit_alphatest",
                                        "wc_unlit_replace_lin_nocast",
                                        LitBlend::REPLACE,
                                        OPAQUE_SORTS,
                                        IW3_UNLIT_ALPHATEST_RULES,
                                        IW4_UNLIT_REPLACE_RULES,
                                        IW3_WORLD_UNLIT_ALPHATEST_DIGESTS,
                                        IW4_WORLD_UNLIT_LIN_DIGESTS,
                                        true)),
            WorldUnlit("wc_unlit_replace",
                       "wc_unlit_replace_lin_nocast",
                       LitBlend::REPLACE,
                       WORLD_REPLACE_SORTS,
                       IW3_UNLIT_REPLACE_PREPASS_RULES,
                       IW4_UNLIT_REPLACE_RULES,
                       IW3_WORLD_UNLIT_REPLACE_DIGESTS,
                       IW4_WORLD_UNLIT_LIN_DIGESTS,
                       true),
            WorldUnlitDistFalloff(),
            WorldShadowCaster(),
            WorldTools(LitBlend::REPLACE, NO_CAMERA_WORLD_SORTS, IW3_TOOLS_RULES, IW4_TOOLS_RULES),
            WorldTools(LitBlend::BLEND, TOOLS_BLEND_SORTS, IW3_TOOLS_BLEND_RULES, IW4_TOOLS_BLEND_RULES),
            WorldDefault(),
            WorldAmbient(),
            WorldSky(),
            WorldWater(LitBlend::BLEND, WORLD_WATER_BLEND_SORTS, IW3_WORLD_WATER_BLEND_RULES, IW4_WORLD_WATER_BLEND_RULES),
            WorldWater(LitBlend::REPLACE, OPAQUE_SORTS, IW3_WORLD_WATER_REPLACE_RULES, IW4_WORLD_WATER_REPLACE_RULES),
        };

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_EFFECT_SLOTS{
            -1, -1, -1, -1, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, -1, -1, 1, -1, -1, -1, -1, -1,
        };

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_EFFECT_SLOTS{
            -1, -1, -1, -1, 0,  0,  0,  0,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1,  -1, -1, -1,
        };

        constexpr PassState WIREFRAME_PASS{.m_bits_0 = 0x88128812u, .m_bits_1 = 0xe49e492cu, .m_follows_cull = false};

        constexpr std::array EFFECT_BLEND_PASSES{
            PassState{.m_bits_0 = 0x19285165u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW3_EFFECT_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_REPLACE_PASSES{
            PassState{.m_bits_0 = 0x58128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true, .m_follows_alpha_test = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array EFFECT_ONE_INV_SRC_ALPHA_PASSES{
            PassState{.m_bits_0 = 0x19288962u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW3_EFFECT_ADD_PASSES{
            PassState{.m_bits_0 = 0x18128922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_ADD_PASSES{
            PassState{.m_bits_0 = 0x19218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW3_EFFECT_SCREEN_PASSES{
            PassState{.m_bits_0 = 0x1812892au, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_SCREEN_PASSES{
            PassState{.m_bits_0 = 0x1921892au, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_ZFEATHER_ADD_PASSES{
            PassState{.m_bits_0 = 0x09218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_ADD_LIN_PASSES{
            PassState{.m_bits_0 = 0x59218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_ZFEATHER_ADD_LIN_PASSES{
            PassState{.m_bits_0 = 0x49218922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr std::array IW4_EFFECT_ZFEATHER_SCREEN_PASSES{
            PassState{.m_bits_0 = 0x0921892au, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
            WIREFRAME_PASS,
        };

        constexpr LitStateRules IW3_EFFECT_BLEND_RULES{.m_slots = IW3_EFFECT_SLOTS, .m_passes = EFFECT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_BLEND_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = EFFECT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_EFFECT_REPLACE_RULES{.m_slots = IW3_EFFECT_SLOTS, .m_passes = IW3_EFFECT_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_REPLACE_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_REPLACE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_EFFECT_ONE_INV_SRC_ALPHA_RULES{
            .m_slots = IW3_EFFECT_SLOTS, .m_passes = EFFECT_ONE_INV_SRC_ALPHA_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ONE_INV_SRC_ALPHA_RULES{
            .m_slots = IW4_EFFECT_SLOTS, .m_passes = EFFECT_ONE_INV_SRC_ALPHA_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_EFFECT_ADD_RULES{.m_slots = IW3_EFFECT_SLOTS, .m_passes = IW3_EFFECT_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ADD_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_EFFECT_SCREEN_RULES{.m_slots = IW3_EFFECT_SLOTS, .m_passes = IW3_EFFECT_SCREEN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_SCREEN_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_SCREEN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ADD_LIN_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_ADD_LIN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ZFEATHER_ADD_LIN_RULES{
            .m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_ZFEATHER_ADD_LIN_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ZFEATHER_ADD_RULES{.m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_ZFEATHER_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_EFFECT_ZFEATHER_SCREEN_RULES{
            .m_slots = IW4_EFFECT_SLOTS, .m_passes = IW4_EFFECT_ZFEATHER_SCREEN_PASSES, .m_culls = BOTH_CULLS};

        constexpr std::array EFFECT_SORTS{LitSort::EFFECT_AUTO,
                                          LitSort::EFFECT_BLEND_ADDITIVE,
                                          LitSort::AFTER_EFFECTS_MIDDLE,
                                          LitSort::AFTER_EFFECTS_TOP,
                                          LitSort::VIEWMODEL_EFFECT,
                                          LitSort::DECAL_BOTTOM_1,
                                          LitSort::DECAL_BOTTOM_2,
                                          LitSort::DECAL_BOTTOM_3,
                                          LitSort::STATIC_DECAL,
                                          LitSort::DECAL_MIDDLE_1,
                                          LitSort::DECAL_MIDDLE_2,
                                          LitSort::DECAL_MIDDLE_3,
                                          LitSort::WEAPON_IMPACT,
                                          LitSort::DECAL_TOP_1,
                                          LitSort::DECAL_TOP_2,
                                          LitSort::DECAL_TOP_3};
        constexpr std::array CLOUD_SORTS{LitSort::EFFECT_AUTO,
                                         LitSort::EFFECT_BLEND_ADDITIVE,
                                         LitSort::AFTER_EFFECTS_MIDDLE,
                                         LitSort::AFTER_EFFECTS_TOP,
                                         LitSort::VIEWMODEL_EFFECT,
                                         LitSort::DECAL_BOTTOM_1,
                                         LitSort::DECAL_BOTTOM_2,
                                         LitSort::DECAL_BOTTOM_3,
                                         LitSort::STATIC_DECAL,
                                         LitSort::DECAL_MIDDLE_1,
                                         LitSort::DECAL_MIDDLE_2,
                                         LitSort::DECAL_MIDDLE_3,
                                         LitSort::WEAPON_IMPACT,
                                         LitSort::DECAL_TOP_1,
                                         LitSort::DECAL_TOP_2,
                                         LitSort::DECAL_TOP_3,
                                         LitSort::NO_CAMERA_WORLD};

        constexpr LitFamily Effect(const char* iw3Techset,
                                   const char* iw4Techset,
                                   const LitGeometry geometry,
                                   const LitBlend blend,
                                   const bool feather,
                                   const LitStateRules& iw3Rules,
                                   const LitStateRules& iw4Rules,
                                   const std::span<const char* const> iw3Digests,
                                   const std::span<const char* const> iw4Digests)
        {
            auto family = Lit(
                iw3Techset, iw4Techset, false, false, LitAlphaTest::NONE, blend, false, 0x00, 0x00, EFFECT_SORTS, iw3Rules, iw4Rules, iw3Digests, iw4Digests);
            family.m_shading = LitShading::EFFECT;
            family.m_geometry = geometry;
            family.m_normal = false;
            family.m_sun_fog = false;
            family.m_feather = feather;
            family.m_atlas = true;
            return family;
        }

        constexpr LitFamily EyeOffset(const LitFamily& family)
        {
            auto offset = family;
            offset.m_eye_offset = true;
            return offset;
        }

        constexpr LitFamily ZeroEyeOffset(const LitFamily& family)
        {
            auto offset = family;
            offset.m_zero_eye_offset = true;
            return offset;
        }

        constexpr LitFamily Unpremultiplied(const LitFamily& family)
        {
            auto verified = family;
            verified.m_iw3_unpremultiplied_digests = family.m_iw3_digests;
            verified.m_iw4_unpremultiplied_digests = family.m_iw4_digests;
            return verified;
        }

        constexpr LitFamily SunFog(const LitFamily& family)
        {
            auto fogged = family;
            fogged.m_sun_fog = true;
            return fogged;
        }

        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_DISTORTION_SLOTS{
            -1, -1, -1, -1, -1, 0,  0,  0,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1,  -1, -1, -1,
        };
        constexpr LitStateRules IW4_DISTORTION_RULES{.m_slots = IW4_DISTORTION_SLOTS, .m_passes = EFFECT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr std::array WORLD_DISTORTION_PASSES{
            PassState{.m_bits_0 = 0x18128812u, .m_bits_1 = 0x0000000du, .m_follows_cull = true},
            WIREFRAME_PASS,
        };
        constexpr LitStateRules IW3_WORLD_DISTORTION_RULES{.m_slots = IW3_EFFECT_SLOTS, .m_passes = WORLD_DISTORTION_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_WORLD_DISTORTION_RULES{.m_slots = IW4_DISTORTION_SLOTS, .m_passes = WORLD_DISTORTION_PASSES, .m_culls = BOTH_CULLS};
        constexpr std::array<const char*, 1> IW3_WORLD_DISTORTION_SCALE_ZFEATHER_DIGESTS{"365cb878f376455ada8b9c2e07768616027f78e62e12049627de4874a17ebc22"};
        constexpr std::array<const char*, 1> IW4_WORLD_DISTORTION_SCALE_ZFEATHER_DIGESTS{"ab1add05cbb34e64a0f91f4a88385e222ccb2e408d2af53fc168f51582f92130"};
        constexpr std::array DISTORTION_SORTS{LitSort::DISTORTION};
        constexpr std::array<const char*, 1> IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS{
            "e3bea38e83384409e44663b023bad98a83ff965afecdd41157b25d9f3dee5488"};
        constexpr std::array<const char*, 1> IW4_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS{
            "b82b47e2ff8097894f1b69230b9b263f5ffe236e716a69482e079ee01dd26dc4"};
        constexpr std::array<const char*, 1> IW4_MODEL_ZFEATHER_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS{
            "50690f913844303c299c00881dba00d098f9d6be319a1ca10892564ac35e1cda"};
        constexpr std::array<const char*, 1> IW3_MODEL_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS{"1c6aa2cea140ce87e2b5156d044ba1784f61b8f3c04a9005b18e6f0b37178916"};
        constexpr std::array<const char*, 1> IW4_MODEL_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS{"7c55f362ef3a6e1645c436d9a6122b344326fe2da2a8eac37cd4663c817487f7"};
        constexpr std::array<const char*, 1> IW4_MODEL_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS{
            "dfb9930cde4992074afddc18faf0e9dcc9999c0f51be496877e46e2814f07e8a"};
        constexpr std::array<const char*, 1> IW4_MODEL_FALLOFF_ADD_LIN_NOFOG_DIGESTS{"73e7f700524f93afee25d4d3b524dfb06ad4a3b7e4336fe6703a562e52624ffa"};
        constexpr std::array<const char*, 1> IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS{"fa959e07e661b1c197c2f0699a661ce29738f392b463d3ef7c1089d77463d44b"};
        constexpr std::array<const char*, 1> IW4_MODEL_ZFEATHER_FALLOFF_ADD_LIN_NOFOG_DIGESTS{
            "45f6a7fe86edb338423e08ea5485a336621ffa0e11e5b15879e939788025af25"};
        constexpr std::array<const char*, 1> IW3_MODEL_FALLOFF_ADD_NOFOG_DIGESTS{"10e9a5672c791aa82bb63d21812b3ffcd15716664c59dca8aae10761615acf61"};
        constexpr std::array<const char*, 1> IW4_MODEL_FALLOFF_ADD_NOFOG_DIGESTS{"6ccb9ce1bcc58f7e8928d223ff4d84b7b593ff545051aa48df0687109d18f13e"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_FALLOFF_ADD_DIGESTS{"7dfed32246ff16109ca9263730a24d174d0a9a628b202f3208cdaa0043afea0f"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_FALLOFF_ADD_DIGESTS{"ddab020fa165116d1b70d223db9e3a873ea8aa9ad3134047df70755fafb35879"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_FALLOFF_DIGESTS{"b18af1660d902921fefe59f54dc8c99b86020e53b89b1237a96ae2a86b57360e"};
        constexpr std::array<const char*, 3> IW4_EFFECT_ZFEATHER_FALLOFF_BLEND_DIGESTS{"e730b2d027e8348d24b1879abacaaf45940083ce1a144b510fb5e78336696946",
                                                                                       "68eb38e1ce26084e959499489716fae46f6a17849624f6d02db8042783c540fa",
                                                                                       "ffb7c75968cf2df67cbf8d403620df28ba22b7a99e5f1aa310ca0dffe214051f"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS{"fa959e07e661b1c197c2f0699a661ce29738f392b463d3ef7c1089d77463d44b"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS{"c44828eb27e16ae0ab6a8bc35db1c726998f6fa831d514dac106e5afb70221f3"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_FALLOFF_SCREEN_NOFOG_DIGESTS{
            "a2967554e1529d3f88f0acdb83d5571d53976d2ba116237477e67b13c352667a"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_OUTDOOR_DIGESTS{"e3d69c98cc6da0f4eed7e02ec620897e0128f773c06c1ca3eab8ef3bd730fcb8"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_OUTDOOR_BLEND_DIGESTS{"7aab0ff0b5926b8e83feaf7b71dd2c8bd2916fde289c4a74268e027cee4d9457"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ADD_EYEOFFSET_DIGESTS{"391d601ded18396dc175783e234fbe252e49b0bfe5125edc31ab6465c1a1a3f3"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ADD_EYEOFFSET_DIGESTS{"a00ef3f1070e4e4502bcf00008d5419ab5358e1474d047d7b7af0b055c770b9a"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_ADD_NOFOG_EYEOFFSET_DIGESTS{
            "11a78d5ca0074546dd9b5bba68e1e7c9624e559f8fc61ea97aaca1239a2c6eaf"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_ADD_NOFOG_EYEOFFSET_DIGESTS{
            "a2186b65088d79a6488625a362d0f02c0f8c52a2d33e7d3a54f8b8965af2296f"};
        constexpr std::array<const char*, 1> IW3_EFFECT_ZFEATHER_ADD_EYEOFFSET_DIGESTS{"08c71209d307667f9bca0ee63e691313007044d5a0a3de24a49cd41760cdc794"};
        constexpr std::array<const char*, 1> IW4_EFFECT_ZFEATHER_ADD_EYEOFFSET_DIGESTS{"1a0777167c1e752c6600cc3d9e9580223f52d4ce0749c3bee93ae425d927d472"};
        constexpr std::array<const char*, 1> IW3_DISTORTION_SCALE_ZFEATHER_DIGESTS{"de63c369083848e9fbc5d1482289049d27e22e4c4b58558957dcd4842c8e9774"};
        constexpr std::array<const char*, 1> IW4_DISTORTION_SCALE_ZFEATHER_DIGESTS{"82c71e711ece49415b6a6856152024ad2b7bf5f02d82082c488427a2bfbbd7be"};

        constexpr LitFamily Distortion(const char* techset,
                                       const LitStateRules& iw3Rules,
                                       const LitStateRules& iw4Rules,
                                       const std::span<const char* const> iw3Digests,
                                       const std::span<const char* const> iw4Digests)
        {
            auto family = Effect(techset, techset, LitGeometry::CODE, LitBlend::BLEND, false, iw3Rules, iw4Rules, iw3Digests, iw4Digests);
            family.m_shading = LitShading::DISTORTION;
            family.m_tint = false;
            family.m_atlas = false;
            family.m_sorts = DISTORTION_SORTS;
            return family;
        }

        constexpr LitFamily WorldDistortion()
        {
            auto family = Distortion("wc_distortion_scale_zfeather",
                                     IW3_WORLD_DISTORTION_RULES,
                                     IW4_WORLD_DISTORTION_RULES,
                                     IW3_WORLD_DISTORTION_SCALE_ZFEATHER_DIGESTS,
                                     IW4_WORLD_DISTORTION_SCALE_ZFEATHER_DIGESTS);
            family.m_geometry = LitGeometry::WORLD;
            return family;
        }

        constexpr std::array<signed char, IW3::TECHNIQUE_COUNT> IW3_CLOUD_SLOTS{
            -1, -1, -1, -1, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        };
        constexpr std::array<signed char, IW4::TECHNIQUE_COUNT> IW4_CLOUD_SLOTS{
            -1, -1, -1, -1, 0,  0,  0,  0,  0,  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        };
        constexpr std::array IW3_CLOUD_ADD_PASSES{
            PassState{.m_bits_0 = 0x19284922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
        };
        constexpr std::array IW4_CLOUD_ADD_PASSES{
            PassState{.m_bits_0 = 0x19214922u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
        };
        constexpr std::array CLOUD_SRC_ALPHA_ONE_PASSES{
            PassState{.m_bits_0 = 0x19285125u, .m_bits_1 = 0x0000000cu, .m_follows_cull = true, .m_follows_depth_test = true},
        };
        constexpr LitStateRules IW3_CLOUD_SRC_ALPHA_ONE_RULES{.m_slots = IW3_CLOUD_SLOTS, .m_passes = CLOUD_SRC_ALPHA_ONE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_CLOUD_SRC_ALPHA_ONE_RULES{.m_slots = IW4_CLOUD_SLOTS, .m_passes = CLOUD_SRC_ALPHA_ONE_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_CLOUD_BLEND_RULES{.m_slots = IW3_CLOUD_SLOTS, .m_passes = EFFECT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_CLOUD_BLEND_RULES{.m_slots = IW4_CLOUD_SLOTS, .m_passes = EFFECT_BLEND_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW3_CLOUD_ADD_RULES{.m_slots = IW3_CLOUD_SLOTS, .m_passes = IW3_CLOUD_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr LitStateRules IW4_CLOUD_ADD_RULES{.m_slots = IW4_CLOUD_SLOTS, .m_passes = IW4_CLOUD_ADD_PASSES, .m_culls = BOTH_CULLS};
        constexpr std::array<const char*, 1> IW3_PARTICLE_CLOUD_DIGESTS{"a9cf6c11428d4003b007ae168950ab5b46b1a13bcbf47d6debe538721d1cd881"};
        constexpr std::array<const char*, 1> IW4_PARTICLE_CLOUD_DIGESTS{"f26fa0ffa305f969abcfd1d14728ef2f4bdb9c16117a2f6b6c57b853519913bb"};
        constexpr std::array<const char*, 1> IW3_PARTICLE_CLOUD_OUTDOOR_DIGESTS{"a9dba079bb536e85a2ced671fda5697b6ad4c0b874adcd6e046b3fd06eddb616"};
        constexpr std::array<const char*, 1> IW4_PARTICLE_CLOUD_OUTDOOR_DIGESTS{"49d88159da99fbf5658adbffe4539e80d0bb0e2380d3ef3ac88c9f5e4fbcfcdc"};
        constexpr std::array<const char*, 1> IW3_PARTICLE_CLOUD_ADD_DIGESTS{"96178c03ad1beb647dc2da4e9906b994a0e9cf1c718d77baab1d86792ace8a91"};
        constexpr std::array<const char*, 1> IW4_PARTICLE_CLOUD_ADD_DIGESTS{"2c39695ea89916f7a424d17129e83afb5bd126ba27222898fffb021a43bef165"};
        constexpr std::array<const char*, 1> IW3_PARTICLE_CLOUD_OUTDOOR_ADD_DIGESTS{"778abbdf037a04416cc2a9b39e800b847212704cb357b4b5f17dccb963fde3dc"};
        constexpr std::array<const char*, 1> IW4_PARTICLE_CLOUD_OUTDOOR_ADD_DIGESTS{"137968cfa09993b79a475bc2da1d4d20548247f70d30a713f8f116d12a1ec642"};

        constexpr LitFamily Cloud(const char* techset,
                                  const LitBlend blend,
                                  const LitStateRules& iw3Rules,
                                  const LitStateRules& iw4Rules,
                                  const std::span<const char* const> iw3Digests,
                                  const std::span<const char* const> iw4Digests)
        {
            auto family = Effect(techset, techset, LitGeometry::CODE, blend, false, iw3Rules, iw4Rules, iw3Digests, iw4Digests);
            family.m_tint = false;
            family.m_sorts = CLOUD_SORTS;
            return family;
        }

        constexpr std::array LIT_EFFECT_FAMILIES{
            Cloud("particle_cloud", LitBlend::BLEND, IW3_CLOUD_BLEND_RULES, IW4_CLOUD_BLEND_RULES, IW3_PARTICLE_CLOUD_DIGESTS, IW4_PARTICLE_CLOUD_DIGESTS),
            Cloud("particle_cloud",
                  LitBlend::SRC_ALPHA_ONE,
                  IW3_CLOUD_SRC_ALPHA_ONE_RULES,
                  IW4_CLOUD_SRC_ALPHA_ONE_RULES,
                  IW3_PARTICLE_CLOUD_DIGESTS,
                  IW4_PARTICLE_CLOUD_DIGESTS),
            Cloud("particle_cloud_outdoor",
                  LitBlend::BLEND,
                  IW3_CLOUD_BLEND_RULES,
                  IW4_CLOUD_BLEND_RULES,
                  IW3_PARTICLE_CLOUD_OUTDOOR_DIGESTS,
                  IW4_PARTICLE_CLOUD_OUTDOOR_DIGESTS),
            Cloud(
                "particle_cloud_add", LitBlend::ADD, IW3_CLOUD_ADD_RULES, IW4_CLOUD_ADD_RULES, IW3_PARTICLE_CLOUD_ADD_DIGESTS, IW4_PARTICLE_CLOUD_ADD_DIGESTS),
            Cloud("particle_cloud_outdoor_add",
                  LitBlend::ADD,
                  IW3_CLOUD_ADD_RULES,
                  IW4_CLOUD_ADD_RULES,
                  IW3_PARTICLE_CLOUD_OUTDOOR_ADD_DIGESTS,
                  IW4_PARTICLE_CLOUD_OUTDOOR_ADD_DIGESTS),
            WorldDistortion(),
            Distortion("distortion_scale_zfeather",
                       IW3_EFFECT_BLEND_RULES,
                       IW4_DISTORTION_RULES,
                       IW3_DISTORTION_SCALE_ZFEATHER_DIGESTS,
                       IW4_DISTORTION_SCALE_ZFEATHER_DIGESTS),
            Effect("effect",
                   "effect_blend",
                   LitGeometry::CODE,
                   LitBlend::BLEND,
                   false,
                   IW3_EFFECT_BLEND_RULES,
                   IW4_EFFECT_BLEND_RULES,
                   IW3_EFFECT_DIGESTS,
                   IW4_EFFECT_BLEND_DIGESTS),
            Effect("effect",
                   "effect_replace_lin",
                   LitGeometry::CODE,
                   LitBlend::REPLACE,
                   false,
                   IW3_EFFECT_REPLACE_RULES,
                   IW4_EFFECT_REPLACE_RULES,
                   IW3_EFFECT_DIGESTS,
                   IW4_EFFECT_REPLACE_LIN_DIGESTS),
            Falloff(Effect("effect_falloff",
                           "effect_falloff_blend",
                           LitGeometry::CODE,
                           LitBlend::BLEND,
                           false,
                           IW3_EFFECT_BLEND_RULES,
                           IW4_EFFECT_BLEND_RULES,
                           IW3_EFFECT_FALLOFF_DIGESTS,
                           IW4_EFFECT_FALLOFF_BLEND_DIGESTS)),
            Effect("effect_nofog",
                   "effect_blend_nofog",
                   LitGeometry::CODE,
                   LitBlend::BLEND,
                   false,
                   IW3_EFFECT_BLEND_RULES,
                   IW4_EFFECT_BLEND_RULES,
                   IW3_EFFECT_NOFOG_DIGESTS,
                   IW4_EFFECT_BLEND_NOFOG_DIGESTS),
            Effect("effect_add",
                   "effect_add",
                   LitGeometry::CODE,
                   LitBlend::ADD,
                   false,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ADD_RULES,
                   IW3_EFFECT_ADD_DIGESTS,
                   IW4_EFFECT_ADD_DIGESTS),
            Effect("effect_add",
                   "effect_screen",
                   LitGeometry::CODE,
                   LitBlend::SCREEN,
                   false,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_SCREEN_RULES,
                   IW3_EFFECT_ADD_DIGESTS,
                   IW4_EFFECT_SCREEN_DIGESTS),
            Effect("effect_add_nofog",
                   "effect_add_nofog",
                   LitGeometry::CODE,
                   LitBlend::ADD,
                   false,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ADD_RULES,
                   IW3_EFFECT_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_ADD_NOFOG_DIGESTS),
            Effect("effect_add_nofog",
                   "effect_screen_nofog",
                   LitGeometry::CODE,
                   LitBlend::SCREEN,
                   false,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_SCREEN_RULES,
                   IW3_EFFECT_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_SCREEN_NOFOG_DIGESTS),
            SunFog(Effect("effect_zfeather",
                          "effect_zfeather_blend",
                          LitGeometry::CODE,
                          LitBlend::BLEND,
                          true,
                          IW3_EFFECT_BLEND_RULES,
                          IW4_EFFECT_BLEND_RULES,
                          IW3_EFFECT_ZFEATHER_DIGESTS,
                          IW4_EFFECT_ZFEATHER_BLEND_DIGESTS)),
            SunFog(Falloff(Effect("effect_zfeather_falloff",
                                  "effect_zfeather_falloff_blend",
                                  LitGeometry::CODE,
                                  LitBlend::BLEND,
                                  true,
                                  IW3_EFFECT_BLEND_RULES,
                                  IW4_EFFECT_BLEND_RULES,
                                  IW3_EFFECT_ZFEATHER_FALLOFF_DIGESTS,
                                  IW4_EFFECT_ZFEATHER_FALLOFF_BLEND_DIGESTS))),
            Falloff(Effect("effect_zfeather_falloff_add",
                           "effect_zfeather_falloff_add",
                           LitGeometry::CODE,
                           LitBlend::ADD,
                           true,
                           IW3_EFFECT_ADD_RULES,
                           IW4_EFFECT_ZFEATHER_ADD_RULES,
                           IW3_EFFECT_ZFEATHER_FALLOFF_ADD_DIGESTS,
                           IW4_EFFECT_ZFEATHER_FALLOFF_ADD_DIGESTS)),
            Falloff(Effect("effect_zfeather_falloff_add_nofog",
                           "effect_zfeather_falloff_add_nofog",
                           LitGeometry::CODE,
                           LitBlend::ADD,
                           true,
                           IW3_EFFECT_ADD_RULES,
                           IW4_EFFECT_ZFEATHER_ADD_RULES,
                           IW3_EFFECT_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS,
                           IW4_EFFECT_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS)),
            Falloff(Effect("effect_zfeather_falloff_add_nofog",
                           "effect_zfeather_falloff_screen_nofog",
                           LitGeometry::CODE,
                           LitBlend::SCREEN,
                           true,
                           IW3_EFFECT_SCREEN_RULES,
                           IW4_EFFECT_ZFEATHER_SCREEN_RULES,
                           IW3_EFFECT_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS,
                           IW4_EFFECT_ZFEATHER_FALLOFF_SCREEN_NOFOG_DIGESTS)),
            SunFog(Effect("effect_zfeather_outdoor",
                          "effect_zfeather_outdoor_blend",
                          LitGeometry::CODE,
                          LitBlend::BLEND,
                          true,
                          IW3_EFFECT_BLEND_RULES,
                          IW4_EFFECT_BLEND_RULES,
                          IW3_EFFECT_ZFEATHER_OUTDOOR_DIGESTS,
                          IW4_EFFECT_ZFEATHER_OUTDOOR_BLEND_DIGESTS)),
            UnreadFeather(Untinted(EyeOffset(Effect("effect_add_eyeoffset",
                                                    "effect_add_eyeoffset",
                                                    LitGeometry::CODE,
                                                    LitBlend::ADD,
                                                    false,
                                                    IW3_EFFECT_ADD_RULES,
                                                    IW4_EFFECT_ADD_RULES,
                                                    IW3_EFFECT_ADD_EYEOFFSET_DIGESTS,
                                                    IW4_EFFECT_ADD_EYEOFFSET_DIGESTS)))),
            UnreadFeather(Untinted(EyeOffset(Effect("mc_effect_add_eyeoffset",
                                                    "mc_effect_add_eyeoffset",
                                                    LitGeometry::MODEL,
                                                    LitBlend::SCREEN,
                                                    false,
                                                    IW3_EFFECT_SCREEN_RULES,
                                                    IW4_EFFECT_SCREEN_RULES,
                                                    IW3_EFFECT_ADD_EYEOFFSET_DIGESTS,
                                                    IW4_EFFECT_ADD_EYEOFFSET_DIGESTS)))),
            EyeOffset(Effect("effect_zfeather_add_nofog_eyeoffset",
                             "effect_zfeather_add_nofog_eyeoffset",
                             LitGeometry::CODE,
                             LitBlend::ADD,
                             true,
                             IW3_EFFECT_ADD_RULES,
                             IW4_EFFECT_ZFEATHER_ADD_RULES,
                             IW3_EFFECT_ZFEATHER_ADD_NOFOG_EYEOFFSET_DIGESTS,
                             IW4_EFFECT_ZFEATHER_ADD_NOFOG_EYEOFFSET_DIGESTS)),
            EyeOffset(Effect("effect_zfeather_add_eyeoffset",
                             "effect_zfeather_add_eyeoffset",
                             LitGeometry::CODE,
                             LitBlend::ADD,
                             true,
                             IW3_EFFECT_ADD_RULES,
                             IW4_EFFECT_ZFEATHER_ADD_RULES,
                             IW3_EFFECT_ZFEATHER_ADD_EYEOFFSET_DIGESTS,
                             IW4_EFFECT_ZFEATHER_ADD_EYEOFFSET_DIGESTS)),
            Effect("effect_zfeather_nofog",
                   "effect_zfeather_blend_nofog",
                   LitGeometry::CODE,
                   LitBlend::BLEND,
                   true,
                   IW3_EFFECT_BLEND_RULES,
                   IW4_EFFECT_BLEND_RULES,
                   IW3_EFFECT_ZFEATHER_NOFOG_DIGESTS,
                   IW4_EFFECT_ZFEATHER_BLEND_NOFOG_DIGESTS),
            Effect("effect_zfeather_add",
                   "effect_zfeather_add",
                   LitGeometry::CODE,
                   LitBlend::ADD,
                   true,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ZFEATHER_ADD_RULES,
                   IW3_EFFECT_ZFEATHER_ADD_DIGESTS,
                   IW4_EFFECT_ZFEATHER_ADD_DIGESTS),
            Effect("effect_zfeather_add",
                   "effect_zfeather_screen",
                   LitGeometry::CODE,
                   LitBlend::SCREEN,
                   true,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_ZFEATHER_SCREEN_RULES,
                   IW3_EFFECT_ZFEATHER_ADD_DIGESTS,
                   IW4_EFFECT_ZFEATHER_SCREEN_DIGESTS),
            Effect("effect_zfeather_add_nofog",
                   "effect_zfeather_add_nofog",
                   LitGeometry::CODE,
                   LitBlend::ADD,
                   true,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ZFEATHER_ADD_RULES,
                   IW3_EFFECT_ZFEATHER_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_ZFEATHER_ADD_NOFOG_DIGESTS),
            Effect("effect_zfeather_add_nofog",
                   "effect_zfeather_screen_nofog",
                   LitGeometry::CODE,
                   LitBlend::SCREEN,
                   true,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_ZFEATHER_SCREEN_RULES,
                   IW3_EFFECT_ZFEATHER_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_ZFEATHER_SCREEN_NOFOG_DIGESTS),
            Effect("mc_effect",
                   "mc_effect_blend",
                   LitGeometry::MODEL,
                   LitBlend::BLEND,
                   false,
                   IW3_EFFECT_BLEND_RULES,
                   IW4_EFFECT_BLEND_RULES,
                   IW3_EFFECT_DIGESTS,
                   IW4_EFFECT_BLEND_DIGESTS),
            Effect("mc_effect",
                   "mc_effect_replace_lin",
                   LitGeometry::MODEL,
                   LitBlend::REPLACE,
                   false,
                   IW3_EFFECT_REPLACE_RULES,
                   IW4_EFFECT_REPLACE_RULES,
                   IW3_EFFECT_DIGESTS,
                   IW4_EFFECT_REPLACE_LIN_DIGESTS),
            Unpremultiplied(Effect("mc_effect",
                                   "mc_effect_replace",
                                   LitGeometry::MODEL,
                                   LitBlend::ONE_INV_SRC_ALPHA,
                                   false,
                                   IW3_EFFECT_ONE_INV_SRC_ALPHA_RULES,
                                   IW4_EFFECT_ONE_INV_SRC_ALPHA_RULES,
                                   IW3_EFFECT_DIGESTS,
                                   IW4_EFFECT_BLEND_DIGESTS)),
            Effect("mc_effect_nofog",
                   "mc_effect_blend_nofog",
                   LitGeometry::MODEL,
                   LitBlend::BLEND,
                   false,
                   IW3_EFFECT_BLEND_RULES,
                   IW4_EFFECT_BLEND_RULES,
                   IW3_EFFECT_NOFOG_DIGESTS,
                   IW4_EFFECT_BLEND_NOFOG_DIGESTS),
            Effect("mc_effect_add",
                   "mc_effect_add",
                   LitGeometry::MODEL,
                   LitBlend::ADD,
                   false,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ADD_RULES,
                   IW3_EFFECT_ADD_DIGESTS,
                   IW4_EFFECT_ADD_DIGESTS),
            Effect("mc_effect_add",
                   "mc_effect_screen",
                   LitGeometry::MODEL,
                   LitBlend::SCREEN,
                   false,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_SCREEN_RULES,
                   IW3_EFFECT_ADD_DIGESTS,
                   IW4_EFFECT_SCREEN_DIGESTS),
            Effect("mc_effect_add_nofog",
                   "mc_effect_add_nofog",
                   LitGeometry::MODEL,
                   LitBlend::ADD,
                   false,
                   IW3_EFFECT_ADD_RULES,
                   IW4_EFFECT_ADD_RULES,
                   IW3_EFFECT_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_ADD_NOFOG_DIGESTS),
            Effect("mc_effect_add_nofog",
                   "mc_effect_screen_nofog",
                   LitGeometry::MODEL,
                   LitBlend::SCREEN,
                   false,
                   IW3_EFFECT_SCREEN_RULES,
                   IW4_EFFECT_SCREEN_RULES,
                   IW3_EFFECT_ADD_NOFOG_DIGESTS,
                   IW4_EFFECT_SCREEN_NOFOG_DIGESTS),
            Falloff(EyeOffset(Effect("mc_effect_zfeather_falloff_add_nofog_eyeoffset",
                                     "mc_effect_zfeather_falloff_add_nofog_eyeoffset",
                                     LitGeometry::MODEL,
                                     LitBlend::ADD,
                                     true,
                                     IW3_EFFECT_ADD_RULES,
                                     IW4_EFFECT_ZFEATHER_ADD_RULES,
                                     IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS,
                                     IW4_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(EyeOffset(Effect("mc_effect_zfeather_falloff_add_nofog_eyeoffset",
                                     "mc_effect_zfeather_falloff_screen_nofog_eyeoffset",
                                     LitGeometry::MODEL,
                                     LitBlend::SCREEN,
                                     true,
                                     IW3_EFFECT_SCREEN_RULES,
                                     IW4_EFFECT_ZFEATHER_SCREEN_RULES,
                                     IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS,
                                     IW4_MODEL_ZFEATHER_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(EyeOffset(Effect("mc_effect_falloff_add_nofog_eyeoffset",
                                     "mc_effect_falloff_add_nofog_eyeoffset",
                                     LitGeometry::MODEL,
                                     LitBlend::ADD,
                                     false,
                                     IW3_EFFECT_ADD_RULES,
                                     IW4_EFFECT_ADD_RULES,
                                     IW3_MODEL_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS,
                                     IW4_MODEL_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(EyeOffset(Effect("mc_effect_falloff_add_nofog_eyeoffset",
                                     "mc_effect_falloff_screen_nofog_eyeoffset",
                                     LitGeometry::MODEL,
                                     LitBlend::SCREEN,
                                     false,
                                     IW3_EFFECT_SCREEN_RULES,
                                     IW4_EFFECT_SCREEN_RULES,
                                     IW3_MODEL_FALLOFF_ADD_NOFOG_EYEOFFSET_DIGESTS,
                                     IW4_MODEL_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(Effect("mc_effect_zfeather_falloff_add_nofog",
                           "mc_effect_zfeather_falloff_add_lin_nofog",
                           LitGeometry::MODEL,
                           LitBlend::ADD,
                           true,
                           IW3_EFFECT_ADD_RULES,
                           IW4_EFFECT_ZFEATHER_ADD_LIN_RULES,
                           IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS,
                           IW4_MODEL_ZFEATHER_FALLOFF_ADD_LIN_NOFOG_DIGESTS)),
            Falloff(ZeroEyeOffset(Effect("mc_effect_zfeather_falloff_add_nofog",
                                         "mc_effect_zfeather_falloff_screen_nofog_eyeoffset",
                                         LitGeometry::MODEL,
                                         LitBlend::SCREEN,
                                         true,
                                         IW3_EFFECT_SCREEN_RULES,
                                         IW4_EFFECT_ZFEATHER_SCREEN_RULES,
                                         IW3_MODEL_ZFEATHER_FALLOFF_ADD_NOFOG_DIGESTS,
                                         IW4_MODEL_ZFEATHER_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(ZeroEyeOffset(Effect("mc_effect_falloff_add_nofog",
                                         "mc_effect_falloff_screen_nofog_eyeoffset",
                                         LitGeometry::MODEL,
                                         LitBlend::SCREEN,
                                         false,
                                         IW3_EFFECT_SCREEN_RULES,
                                         IW4_EFFECT_SCREEN_RULES,
                                         IW3_MODEL_FALLOFF_ADD_NOFOG_DIGESTS,
                                         IW4_MODEL_FALLOFF_SCREEN_NOFOG_EYEOFFSET_DIGESTS))),
            Falloff(Effect("mc_effect_falloff_add_nofog",
                           "mc_effect_falloff_add_lin_nofog",
                           LitGeometry::MODEL,
                           LitBlend::ADD,
                           false,
                           IW3_EFFECT_ADD_RULES,
                           IW4_EFFECT_ADD_LIN_RULES,
                           IW3_MODEL_FALLOFF_ADD_NOFOG_DIGESTS,
                           IW4_MODEL_FALLOFF_ADD_LIN_NOFOG_DIGESTS)),
            Falloff(Effect("mc_effect_falloff_add_nofog",
                           "mc_effect_falloff_add_nofog",
                           LitGeometry::MODEL,
                           LitBlend::ADD,
                           false,
                           IW3_EFFECT_ADD_RULES,
                           IW4_EFFECT_ADD_RULES,
                           IW3_MODEL_FALLOFF_ADD_NOFOG_DIGESTS,
                           IW4_MODEL_FALLOFF_ADD_NOFOG_DIGESTS)),
        };

        constexpr std::array SORT_KEYS{
            LitSortKeys{.m_sort = LitSort::OPAQUE_AMBIENT,        .m_iw3 = 3,                       .m_iw4 = 0                      },
            LitSortKeys{.m_sort = LitSort::OPAQUE,                .m_iw3 = LIT_OPAQUE_SORT_KEY_IW3, .m_iw4 = LIT_OPAQUE_SORT_KEY_IW4},
            LitSortKeys{.m_sort = LitSort::BLEND_ADDITIVE,        .m_iw3 = 43,                      .m_iw4 = 29                     },
            LitSortKeys{.m_sort = LitSort::WINDOW_INSIDE,         .m_iw3 = 38,                      .m_iw4 = 24                     },
            LitSortKeys{.m_sort = LitSort::WINDOW_OUTSIDE,        .m_iw3 = 39,                      .m_iw4 = 25                     },
            LitSortKeys{.m_sort = LitSort::VIEWMODEL_EFFECT,      .m_iw3 = 59,                      .m_iw4 = 53                     },
            LitSortKeys{.m_sort = LitSort::VIEWMODEL_LIT,         .m_iw3 = 59,                      .m_iw4 = 33                     },
            LitSortKeys{.m_sort = LitSort::SKY,                   .m_iw3 = 5,                       .m_iw4 = 2                      },
            LitSortKeys{.m_sort = LitSort::TRANSPARENT_WATER,     .m_iw3 = 36,                      .m_iw4 = 20                     },
            LitSortKeys{.m_sort = LitSort::MULTIPLICATIVE,        .m_iw3 = 32,                      .m_iw4 = 17                     },
            LitSortKeys{.m_sort = LitSort::EFFECT_BLEND_ADDITIVE, .m_iw3 = 43,                      .m_iw4 = 47                     },
            LitSortKeys{.m_sort = LitSort::EFFECT_AUTO,           .m_iw3 = 48,                      .m_iw4 = 48                     },
            LitSortKeys{.m_sort = LitSort::AFTER_EFFECTS_MIDDLE,  .m_iw3 = 57,                      .m_iw4 = 50                     },
            LitSortKeys{.m_sort = LitSort::AFTER_EFFECTS_TOP,     .m_iw3 = 58,                      .m_iw4 = 51                     },
            LitSortKeys{.m_sort = LitSort::NO_CAMERA_WORLD,       .m_iw3 = 4,                       .m_iw4 = 34                     },
            LitSortKeys{.m_sort = LitSort::NO_CAMERA_MODEL,       .m_iw3 = 12,                      .m_iw4 = 34                     },
            LitSortKeys{.m_sort = LitSort::DECAL_BOTTOM_1,        .m_iw3 = 9,                       .m_iw4 = 6                      },
            LitSortKeys{.m_sort = LitSort::DECAL_BOTTOM_2,        .m_iw3 = 10,                      .m_iw4 = 7                      },
            LitSortKeys{.m_sort = LitSort::DECAL_BOTTOM_3,        .m_iw3 = 11,                      .m_iw4 = 8                      },
            LitSortKeys{.m_sort = LitSort::STATIC_DECAL,          .m_iw3 = 12,                      .m_iw4 = 9                      },
            LitSortKeys{.m_sort = LitSort::DECAL_MIDDLE_1,        .m_iw3 = 13,                      .m_iw4 = 10                     },
            LitSortKeys{.m_sort = LitSort::DECAL_MIDDLE_2,        .m_iw3 = 14,                      .m_iw4 = 11                     },
            LitSortKeys{.m_sort = LitSort::DECAL_MIDDLE_3,        .m_iw3 = 15,                      .m_iw4 = 12                     },
            LitSortKeys{.m_sort = LitSort::WEAPON_IMPACT,         .m_iw3 = 24,                      .m_iw4 = 13                     },
            LitSortKeys{.m_sort = LitSort::DECAL_TOP_1,           .m_iw3 = 29,                      .m_iw4 = 14                     },
            LitSortKeys{.m_sort = LitSort::DECAL_TOP_2,           .m_iw3 = 30,                      .m_iw4 = 15                     },
            LitSortKeys{.m_sort = LitSort::DECAL_TOP_3,           .m_iw3 = 31,                      .m_iw4 = 16                     },
            LitSortKeys{.m_sort = LitSort::DISTORTION,            .m_iw3 = 0,                       .m_iw4 = 43                     },
        };

        constexpr std::uint32_t BLEND_ONE = 2;
        constexpr std::uint32_t BLEND_SRC_ALPHA = 5;
        constexpr std::uint32_t BLEND_INV_SRC_ALPHA = 6;

        constexpr std::uint32_t ALPHA_TEST_FIELD = 0x3800u;
        constexpr std::uint32_t ALPHA_TEST_DISABLED = 0x0800u;
        constexpr std::uint32_t ALPHA_TEST_GE128 = 0x3000u;
        constexpr std::uint32_t DEPTH_WRITE = 0x1u;
        constexpr std::uint32_t DEPTH_TEST_FIELD = 0xeu;
        constexpr std::uint32_t POLYGON_OFFSET_FIELD = 0x30u;
        constexpr unsigned POLYGON_OFFSET_SHIFT = 4;
        constexpr unsigned BUILD_FLOATZ_SLOT = 1;
        constexpr std::array<unsigned, 2> IW3_DEBUG_BUMPMAP_SLOTS{32, 33};
        constexpr std::array<unsigned, 2> IW4_DEBUG_BUMPMAP_SLOTS{46, 47};

        bool IsDecalSort(const LitSort sort)
        {
            return sort >= LitSort::DECAL_BOTTOM_1;
        }

        std::uint32_t DepthTestBits(const LitDepthTest depthTest)
        {
            switch (depthTest)
            {
            case LitDepthTest::LESS_EQUAL:
                return 0xcu;
            case LitDepthTest::LESS:
                return 0x4u;
            case LitDepthTest::EQUAL:
                return 0x8u;
            case LitDepthTest::ALWAYS:
                return 0x0u;
            case LitDepthTest::DISABLED:
                return 0x2u;
            }
            return 0xcu;
        }

        StateTable DeriveStates(const LitStateRules& rules,
                                const LitCull cull,
                                const LitAlphaTest alphaTest,
                                const bool depthWrite,
                                const LitPolygonOffset polygonOffset,
                                const LitDepthTest depthTest)
        {
            const auto cullBits = cull == LitCull::BACK ? CULL_BACK : CULL_NONE;
            StateTable table;
            for (const auto slot : rules.m_slots)
            {
                if (slot < 0)
                {
                    table.m_entries.emplace_back(0xff);
                    continue;
                }

                std::vector<std::pair<std::uint32_t, std::uint32_t>> run;
                for (auto index = static_cast<unsigned>(slot);; index++)
                {
                    const auto& pass = rules.m_passes[index];
                    auto bits0 = pass.m_follows_cull ? (pass.m_bits_0 & ~CULL_FIELD) | cullBits : pass.m_bits_0;
                    if (pass.m_follows_alpha_test && alphaTest == LitAlphaTest::GE128)
                        bits0 = (bits0 & ~ALPHA_TEST_FIELD) | ALPHA_TEST_GE128;
                    auto bits1 = pass.m_follows_depth_write && depthWrite ? pass.m_bits_1 | DEPTH_WRITE : pass.m_bits_1;
                    if (pass.m_follows_depth_test)
                        bits1 = (bits1 & ~DEPTH_TEST_FIELD) | DepthTestBits(depthTest);
                    if ((bits1 & POLYGON_OFFSET_FIELD) == 0)
                        bits1 |= static_cast<std::uint32_t>(polygonOffset) << POLYGON_OFFSET_SHIFT;
                    run.emplace_back(bits0, bits1);
                    if (!pass.m_continues)
                        break;
                }

                auto start = table.m_bits.size();
                for (auto candidate = 0u; candidate + run.size() <= table.m_bits.size(); candidate++)
                {
                    if (std::ranges::equal(std::span(table.m_bits).subspan(candidate, run.size()), run))
                    {
                        start = candidate;
                        break;
                    }
                }
                if (start == table.m_bits.size())
                    table.m_bits.insert(table.m_bits.end(), run.begin(), run.end());
                table.m_entries.emplace_back(static_cast<unsigned char>(start));
            }

            return table;
        }

        bool AuthorsAlphaTest(const LitStateRules& rules)
        {
            return std::ranges::any_of(rules.m_passes, &PassState::m_follows_alpha_test);
        }

        bool AuthorsDepthWrite(const LitStateRules& rules)
        {
            return std::ranges::any_of(rules.m_passes, &PassState::m_follows_depth_write);
        }

        bool AuthorsDepthTest(const LitStateRules& rules)
        {
            return std::ranges::any_of(rules.m_passes, &PassState::m_follows_depth_test);
        }

        unsigned Cull(const std::pair<std::uint32_t, std::uint32_t>& bits)
        {
            return bits.first & CULL_FIELD;
        }

        template<typename Material_t> StateTable StatesOf(const Material_t& material, const size_t slotCount)
        {
            StateTable table;
            table.m_entries.assign(reinterpret_cast<const unsigned char*>(material.stateBitsEntry),
                                   reinterpret_cast<const unsigned char*>(material.stateBitsEntry) + slotCount);
            for (auto i = 0u; i < material.stateBitsCount; i++)
                table.m_bits.emplace_back(material.stateBitsTable[i].loadBits.raw[0], material.stateBitsTable[i].loadBits.raw[1]);
            return table;
        }

        bool SameStates(const StateTable& first, const StateTable& second)
        {
            return first.m_entries == second.m_entries && first.m_bits == second.m_bits;
        }

        std::optional<unsigned> ConsensusCull(const StateTable& states, const std::span<const unsigned> slots)
        {
            std::optional<unsigned> cull;
            for (const auto slot : slots)
            {
                const auto entry = states.m_entries[slot];
                if (entry == 0xff)
                    continue;

                const auto slotCull = Cull(states.m_bits[entry]);
                if (cull && *cull != slotCull)
                    return 0u;
                cull = slotCull;
            }

            return cull;
        }

        unsigned char CommonStateFlags(const StateTable& states, const unsigned unlitSlot)
        {
            unsigned char flags = 0;
            const auto entry = states.m_entries[unlitSlot] != 0xff ? states.m_entries[unlitSlot] : 0u;
            const auto bits1 = states.m_bits[entry].second;
            if (bits1 & 0x30u)
                flags |= 0x4;
            if (bits1 & 0x1u)
                flags |= 0x8;
            if (std::ranges::any_of(states.m_bits,
                                    [](const auto& bits)
                                    {
                                        return (bits.second & 0x3du) || !(bits.second & 0x2u);
                                    }))
                flags |= 0x10;
            if (std::ranges::any_of(states.m_bits,
                                    [](const auto& bits)
                                    {
                                        return (bits.second & 0xc0u) != 0;
                                    }))
                flags |= 0x20;
            return flags;
        }

        struct ExpectedTexture
        {
            unsigned m_hash;
            char m_start;
            unsigned char m_semantic;
            const char* m_name;
        };

        std::vector<ExpectedTexture> ExpectedTextures(const LitFamily& family, const unsigned char detailSemantic)
        {
            std::vector<ExpectedTexture> textures;
            if (family.m_specular)
                textures.emplace_back(ExpectedTexture{.m_hash = SPECULAR_MAP_HASH, .m_start = 's', .m_semantic = 8, .m_name = "specularMap"});
            if (family.m_normal)
                textures.emplace_back(ExpectedTexture{.m_hash = NORMAL_MAP_HASH,
                                                      .m_start = 'n',
                                                      .m_semantic = family.m_shading == LitShading::WATER ? WATER_MAP_SEMANTIC : static_cast<unsigned char>(5),
                                                      .m_name = "normalMap"});
            textures.emplace_back(ExpectedTexture{.m_hash = COLOR_MAP_HASH, .m_start = 'c', .m_semantic = 2, .m_name = "colorMap"});
            if (family.m_detail)
                textures.emplace_back(ExpectedTexture{.m_hash = DETAIL_MAP_HASH, .m_start = 'd', .m_semantic = detailSemantic, .m_name = "detailMap"});
            return textures;
        }

        std::vector<unsigned> ExpectedConstants(const LitFamily& family, const bool iw4)
        {
            std::vector<unsigned> constants;
            if (family.m_detail)
                constants.emplace_back(DETAIL_SCALE_HASH);
            if (family.m_specular || family.m_shading == LitShading::WATER)
                constants.emplace_back(ENV_MAP_PARMS_HASH);
            if (family.m_shading == LitShading::WATER)
                constants.emplace_back(WATER_COLOR_HASH);
            if (family.m_tint)
                constants.emplace_back(COLOR_TINT_HASH);
            if (family.m_feather)
                constants.emplace_back(FEATHER_PARMS_HASH);
            if (family.m_shading == LitShading::DISTORTION)
                constants.emplace_back(DISTORTION_SCALE_HASH);
            if (family.m_flag && iw4)
                constants.emplace_back(FLAG_PARMS_HASH);
            if (family.m_eye_offset || (family.m_zero_eye_offset && iw4))
                constants.emplace_back(EYE_OFFSET_PARMS_HASH);
            if (family.m_falloff)
            {
                constants.emplace_back(FALLOFF_BEGIN_COLOR_HASH);
                constants.emplace_back(FALLOFF_END_COLOR_HASH);
                constants.emplace_back(FALLOFF_PARMS_HASH);
            }
            std::ranges::sort(constants);
            return constants;
        }

        template<typename TextureDef_t, typename ConstantDef_t>
        std::expected<LitProperties, std::string> RecoverCommon(const LitFamily& family,
                                                                const bool iw4,
                                                                const unsigned char detailSemantic,
                                                                const TextureDef_t* textureTable,
                                                                const unsigned textureCount,
                                                                const ConstantDef_t* constantTable,
                                                                const unsigned constantCount,
                                                                const unsigned surfaceTypeBits,
                                                                const unsigned surfaceTypeCount)
        {
            LitProperties properties{};
            properties.m_family = &family;

            const auto expectedTextures = ExpectedTextures(family, detailSemantic);
            if (textureCount != expectedTextures.size())
                return std::unexpected(std::format("it has {} textures where its technique set takes {}", textureCount, expectedTextures.size()));

            for (auto i = 0u; i < textureCount; i++)
            {
                const auto& texture = textureTable[i];
                const auto& expected = expectedTextures[i];
                if (texture.nameHash != expected.m_hash || texture.nameStart != expected.m_start || texture.nameEnd != 'p')
                    return std::unexpected(std::format("its texture {} is not the {} its technique set takes", i, expected.m_name));
                if (texture.semantic != expected.m_semantic)
                    return std::unexpected(std::format("its {} has semantic {} instead of {}",
                                                       expected.m_name,
                                                       static_cast<unsigned>(texture.semantic),
                                                       static_cast<unsigned>(expected.m_semantic)));
                if (!texture.u.image)
                    return std::unexpected(std::format("its {} has no {}", expected.m_name, expected.m_semantic == WATER_MAP_SEMANTIC ? "water" : "image"));
                if (family.m_shading == LitShading::SKY)
                {
                    const auto& image = *texture.u.image;
                    if (image.mapType != MAP_TYPE_CUBE)
                        return std::unexpected(std::format(R"(its color map "{}" has mapType {}, while a sky samples a cube map)",
                                                           image.name ? image.name : "",
                                                           static_cast<unsigned>(image.mapType)));
                    if (!image.texture.loadDef)
                        return std::unexpected(
                            std::format(R"(its color map "{}" has no load definition to tell its pixel format)", image.name ? image.name : ""));
                }

                LitTexture lit{};
                lit.m_name_hash = texture.nameHash;
                lit.m_name_start = texture.nameStart;
                lit.m_name_end = texture.nameEnd;
                std::memcpy(&lit.m_sampler_state, &texture.samplerState, 1);
                properties.m_textures.emplace_back(lit);
            }

            auto expectedConstants = ExpectedConstants(family, iw4);
            const auto unreadFeather = family.m_unread_feather && std::ranges::any_of(std::span(constantTable, constantCount),
                                                                                       [](const ConstantDef_t& constant)
                                                                                       {
                                                                                           return constant.nameHash == FEATHER_PARMS_HASH;
                                                                                       });
            if (unreadFeather)
            {
                expectedConstants.emplace_back(FEATHER_PARMS_HASH);
                std::ranges::sort(expectedConstants);
            }
            if (constantCount != expectedConstants.size())
                return std::unexpected(std::format("it has {} constants where its technique set family has {}", constantCount, expectedConstants.size()));

            static constexpr std::array<std::pair<unsigned, const char*>, 11> CONSTANT_NAMES{
                std::pair{EYE_OFFSET_PARMS_HASH,    "eyeOffsetParms"   },
                std::pair{FLAG_PARMS_HASH,          "flagParms"        },
                std::pair{DISTORTION_SCALE_HASH,    "distortionScale"  },
                std::pair{DETAIL_SCALE_HASH,        "detailScale"      },
                std::pair{ENV_MAP_PARMS_HASH,       "envMapParms"      },
                std::pair{COLOR_TINT_HASH,          "colorTint"        },
                std::pair{FALLOFF_BEGIN_COLOR_HASH, "falloffBeginColor"},
                std::pair{FALLOFF_END_COLOR_HASH,   "falloffEndColor"  },
                std::pair{FALLOFF_PARMS_HASH,       "falloffParms"     },
                std::pair{WATER_COLOR_HASH,         "waterColor"       },
                std::pair{FEATHER_PARMS_HASH,       "featherParms"     },
            };
            const auto literalOf = [constantTable, constantCount](const unsigned hash)
            {
                for (auto i = 0u; i < constantCount; i++)
                {
                    if (constantTable[i].nameHash == hash)
                        return std::array{constantTable[i].literal.x, constantTable[i].literal.y, constantTable[i].literal.z, constantTable[i].literal.w};
                }
                return std::array<float, 4>{};
            };
            for (auto i = 0u; i < constantCount; i++)
            {
                const auto& constant = constantTable[i];
                const auto* name = std::ranges::find(CONSTANT_NAMES, expectedConstants[i], &std::pair<unsigned, const char*>::first)->second;
                if (constant.nameHash != expectedConstants[i] || std::strncmp(constant.name, name, sizeof(constant.name)) != 0)
                    return std::unexpected(std::format("its constant {} is not the {} its technique set family takes", i, name));
            }

            if (family.m_tint)
                properties.m_color_tint = literalOf(COLOR_TINT_HASH);
            if (family.m_shading == LitShading::DISTORTION)
                properties.m_distortion_scale = literalOf(DISTORTION_SCALE_HASH);
            if (family.m_eye_offset)
                properties.m_eye_offset = literalOf(EYE_OFFSET_PARMS_HASH);
            if (unreadFeather)
                properties.m_feather = literalOf(FEATHER_PARMS_HASH);
            if (family.m_falloff)
                properties.m_falloff = FalloffParameters{
                    .m_begin_color = literalOf(FALLOFF_BEGIN_COLOR_HASH),
                    .m_end_color = literalOf(FALLOFF_END_COLOR_HASH),
                    .m_parms = literalOf(FALLOFF_PARMS_HASH),
                };

            if (family.m_zero_eye_offset && iw4)
            {
                const auto offset = literalOf(EYE_OFFSET_PARMS_HASH);
                if (offset != ZERO_EYE_OFFSET)
                    return std::unexpected(std::format("its eyeOffsetParms ({}, {}, {}, {}) move it towards the eye, which its IW3 technique set doesn't",
                                                       offset[0],
                                                       offset[1],
                                                       offset[2],
                                                       offset[3]));
            }

            if (family.m_flag && iw4)
            {
                const auto flag = literalOf(FLAG_PARMS_HASH);
                if (flag != IW3_FLAG_PARMS)
                    return std::unexpected(
                        std::format("its flagParms ({}, {}, {}, {}) are not the (1, 0, 0, 0) of IW3's flag animation, which has no speed and no phase",
                                    flag[0],
                                    flag[1],
                                    flag[2],
                                    flag[3]));
            }

            if (family.m_feather)
            {
                const auto feather = literalOf(FEATHER_PARMS_HASH);
                if (!(feather[1] > 0.0f) || feather[2] != 0.0f || feather[3] != 0.0f || std::fabs(feather[0] * feather[1] - 1.0f) > 1e-5f)
                    return std::unexpected(std::format("its featherParms ({}, {}, {}, {}) are not the (1 / depth, depth, 0, 0) the material template writes",
                                                       feather[0],
                                                       feather[1],
                                                       feather[2],
                                                       feather[3]));
                properties.m_feather = feather;
            }

            if (family.m_detail)
            {
                const auto& scale = constantTable[0];
                if (scale.literal.z != 0.0f || scale.literal.w != 0.0f)
                    return std::unexpected(
                        std::format("its detailScale z and w ({}, {}) are not the zeros the material template writes", scale.literal.z, scale.literal.w));
                properties.m_detail_scale = std::array{scale.literal.x, scale.literal.y};
            }

            if (surfaceTypeBits != 0)
            {
                if (std::popcount(surfaceTypeBits) != 1)
                    return std::unexpected(std::format("its surface type bits {:#x} name more than one surface type", surfaceTypeBits));
                properties.m_surface_type = static_cast<unsigned>(std::countr_zero(surfaceTypeBits)) + 1u;
                if (properties.m_surface_type >= surfaceTypeCount)
                    return std::unexpected(std::format("its surface type {} has no counterpart", properties.m_surface_type));
            }

            return properties;
        }

        template<typename Pass_t> unsigned ArgCount(const Pass_t& pass)
        {
            return static_cast<unsigned>(static_cast<unsigned char>(pass.perPrimArgCount)) + static_cast<unsigned char>(pass.perObjArgCount)
                   + static_cast<unsigned char>(pass.stableArgCount);
        }

        template<typename Technique_t> bool SamplesTexture(const Technique_t& technique, const unsigned hash)
        {
            for (auto p = 0u; p < technique.passCount; p++)
            {
                const auto& pass = technique.passArray[p];
                for (auto a = 0u; a < ArgCount(pass); a++)
                {
                    if (pass.args[a].type == 2 && pass.args[a].u.nameHash == hash)
                        return true;
                }
            }
            return false;
        }

        template<typename Techset_t>
        std::optional<std::string> CheckSlotsAndArguments(const Techset_t& techset, const LitStateRules& rules, const LitFamily& family)
        {
            for (auto i = 0u; i < rules.m_slots.size(); i++)
            {
                if ((rules.m_slots[i] >= 0) != (techset.techniques[i] != nullptr))
                    return std::format("its technique slot {} doesn't match the state rules of its family", i);
                if (rules.m_slots[i] < 0)
                    continue;
                auto passes = 1u;
                for (auto index = static_cast<unsigned>(rules.m_slots[i]); rules.m_passes[index].m_continues; index++)
                    passes++;
                if (techset.techniques[i]->passCount != passes)
                    return std::format(R"(its technique "{}" in slot {} has {} passes where its family draws {})",
                                       techset.techniques[i]->name,
                                       i,
                                       static_cast<unsigned>(techset.techniques[i]->passCount),
                                       passes);
            }

            std::vector<unsigned> textures;
            for (const auto& texture : ExpectedTextures(family, 0))
                textures.emplace_back(texture.m_hash);
            const auto constants = ExpectedConstants(family, std::is_same_v<Techset_t, IW4::MaterialTechniqueSet>);

            std::vector<unsigned> read;
            for (const auto* technique : techset.techniques)
            {
                if (!technique)
                    continue;

                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto& pass = technique->passArray[p];
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        const auto& arg = pass.args[a];
                        if (arg.type == 2 && std::ranges::find(textures, arg.u.nameHash) == textures.end())
                            return std::format(
                                R"(its technique "{}" samples a material texture ({:#x}) that the material doesn't have)", technique->name, arg.u.nameHash);
                        if ((arg.type == 0 || arg.type == 6) && std::ranges::find(constants, arg.u.nameHash) == constants.end())
                            return std::format(
                                R"(its technique "{}" reads a material constant ({:#x}) that the material doesn't have)", technique->name, arg.u.nameHash);
                        if (arg.type == 0 || arg.type == 2 || arg.type == 6)
                            read.emplace_back(arg.u.nameHash);
                    }
                }
            }

            if (family.m_alpha_test != LitAlphaTest::NONE && rules.m_slots[BUILD_FLOATZ_SLOT] >= 0
                && !SamplesTexture(*techset.techniques[BUILD_FLOATZ_SLOT], COLOR_MAP_HASH))
                return std::format(R"(its technique "{}" in slot {} decides visibility by the color map's alpha but doesn't sample the color map)",
                                   techset.techniques[BUILD_FLOATZ_SLOT]->name,
                                   BUILD_FLOATZ_SLOT);

            for (const auto hash : textures)
            {
                if (family.m_unread_normal && hash == NORMAL_MAP_HASH)
                    continue;
                if (std::ranges::find(read, hash) == read.end())
                    return std::format("none of its techniques samples the material texture {:#x}", hash);
            }
            for (const auto hash : constants)
            {
                if (hash != COLOR_TINT_HASH && std::ranges::find(read, hash) == read.end())
                    return std::format("none of its techniques reads the material constant {:#x}", hash);
            }

            return std::nullopt;
        }

        constexpr unsigned CUSTOM_SAMPLER_REFLECTION_PROBE_BIT = 1u << 0u;
        constexpr unsigned CUSTOM_SAMPLER_LIGHTMAP_PRIMARY_BIT = 1u << 1u;
        constexpr unsigned CUSTOM_SAMPLER_LIGHTMAP_SECONDARY_BIT = 1u << 2u;
        constexpr unsigned CUSTOM_SAMPLER_LIGHTMAP_BITS = CUSTOM_SAMPLER_LIGHTMAP_PRIMARY_BIT | CUSTOM_SAMPLER_LIGHTMAP_SECONDARY_BIT;
        constexpr unsigned CODE_SAMPLER_MODEL_LIGHTING = 3;

        template<typename Pass_t> bool SamplesModelLighting(const Pass_t& pass)
        {
            for (auto a = 0u; a < ArgCount(pass); a++)
            {
                if (pass.args[a].type == 4 && pass.args[a].u.codeSampler == CODE_SAMPLER_MODEL_LIGHTING)
                    return true;
            }
            return false;
        }

        template<typename Techset_t>
        std::optional<std::string> CheckLighting(const Techset_t& techset, const LitFamily& family, const unsigned firstLitSlot, const unsigned lastLitSlot)
        {
            if (family.m_shading == LitShading::EFFECT || family.m_shading == LitShading::DISTORTION
                || (family.m_geometry == LitGeometry::MODEL && family.m_shading != LitShading::LIT))
                return std::nullopt;
            const auto water = family.m_shading == LitShading::WATER;
            const auto unlitWorld = !water && family.m_shading != LitShading::LIT;

            for (auto slot = firstLitSlot; slot <= lastLitSlot; slot++)
            {
                const auto* technique = techset.techniques[slot];
                if (!technique)
                    continue;

                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto& pass = technique->passArray[p];
                    const auto customSamplers = static_cast<unsigned>(static_cast<unsigned char>(pass.customSamplerFlags));
                    if (water)
                    {
                        if (!(customSamplers & CUSTOM_SAMPLER_REFLECTION_PROBE_BIT))
                            return std::format(
                                R"(its technique "{}" in slot {} doesn't sample the reflection probe that water reflects)", technique->name, slot);
                        if (customSamplers & CUSTOM_SAMPLER_LIGHTMAP_BITS)
                            return std::format(R"(its technique "{}" in slot {} samples a lightmap, which water surfaces don't use)", technique->name, slot);
                        if (SamplesModelLighting(pass))
                            return std::format(
                                R"(its technique "{}" in slot {} samples the model lighting, which world surfaces don't have)", technique->name, slot);
                    }
                    else if (unlitWorld)
                    {
                        if (customSamplers & (CUSTOM_SAMPLER_LIGHTMAP_BITS | CUSTOM_SAMPLER_REFLECTION_PROBE_BIT))
                            return std::format(
                                R"(its technique "{}" in slot {} samples a lightmap or a reflection probe, which unlit world surfaces don't use)",
                                technique->name,
                                slot);
                        if (SamplesModelLighting(pass))
                            return std::format(
                                R"(its technique "{}" in slot {} samples the model lighting, which world surfaces don't have)", technique->name, slot);
                    }
                    else if (family.m_geometry == LitGeometry::WORLD)
                    {
                        if (!(customSamplers & CUSTOM_SAMPLER_LIGHTMAP_SECONDARY_BIT))
                            return std::format(
                                R"(its technique "{}" in slot {} doesn't sample the secondary lightmap that lights world surfaces)", technique->name, slot);
                        if (SamplesModelLighting(pass))
                            return std::format(
                                R"(its technique "{}" in slot {} samples the model lighting, which world surfaces don't have)", technique->name, slot);
                    }
                    else
                    {
                        if (customSamplers & CUSTOM_SAMPLER_LIGHTMAP_BITS)
                            return std::format(R"(its technique "{}" in slot {} samples a lightmap, which models don't have)", technique->name, slot);
                        if (!SamplesModelLighting(pass))
                            return std::format(R"(its technique "{}" in slot {} doesn't sample the model lighting that lights models)", technique->name, slot);
                    }
                }
            }

            return std::nullopt;
        }

        template<typename Techset_t> LitWorldRequirements WorldRequirementsOf(const Techset_t& techset, const LitProperties& properties)
        {
            LitWorldRequirements requirements{};
            for (const auto* technique : techset.techniques)
            {
                if (!technique)
                    continue;
                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto customSamplers = static_cast<unsigned>(static_cast<unsigned char>(technique->passArray[p].customSamplerFlags));
                    requirements.m_primary_lightmap |= (customSamplers & CUSTOM_SAMPLER_LIGHTMAP_PRIMARY_BIT) != 0;
                    requirements.m_secondary_lightmap |= (customSamplers & CUSTOM_SAMPLER_LIGHTMAP_SECONDARY_BIT) != 0;
                    requirements.m_reflection_probe |= (customSamplers & CUSTOM_SAMPLER_REFLECTION_PROBE_BIT) != 0;
                }
            }
            requirements.m_baked_primary_light = (properties.m_family->m_iw3_game_flags & BAKED_PRIMARY_LIGHT_GAME_FLAG) != 0;
            requirements.m_accepted_fog_types = ALL_WORLD_FOG_TYPES;
            return requirements;
        }

        template<typename Techset_t, typename ResolvePixelShader_t>
        std::optional<std::string> CheckCoverage(const Techset_t& techset,
                                                 const LitStateRules& rules,
                                                 const std::span<const unsigned> debugSlots,
                                                 const LitFamily& family,
                                                 const bool verifiedUnpremultiplied,
                                                 const ResolvePixelShader_t& resolvePixelShader)
        {
            if (family.m_shading == LitShading::WATER)
                return std::nullopt;

            for (auto i = 0u; i < rules.m_slots.size(); i++)
            {
                if (rules.m_slots[i] < 0 || std::ranges::find(debugSlots, i) != debugSlots.end())
                    continue;

                const auto& state = rules.m_passes[rules.m_slots[i]];
                const auto bits0 = state.m_bits_0;
                const auto op = (bits0 >> 8) & 7u;
                const auto src = bits0 & 0xfu;
                const auto dst = (bits0 >> 4) & 0xfu;
                const auto blends = op != 0 && (src == BLEND_SRC_ALPHA || dst == BLEND_INV_SRC_ALPHA);
                const auto alphaTested = (bits0 & ALPHA_TEST_FIELD) != ALPHA_TEST_DISABLED || state.m_follows_alpha_test;
                if (!blends && !alphaTested)
                    continue;
                const auto premultiplied = blends && src == BLEND_ONE && dst == BLEND_INV_SRC_ALPHA;
                const auto* use = blends ? "blends by the source alpha" : "tests the source alpha";

                const auto& technique = *techset.techniques[i];
                for (auto p = 0u; p < technique.passCount; p++)
                {
                    const auto& pass = technique.passArray[p];
                    std::optional<unsigned> colorSampler;
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        if (pass.args[a].type == 2 && pass.args[a].u.nameHash == COLOR_MAP_HASH)
                            colorSampler = pass.args[a].dest;
                    }
                    if (!colorSampler)
                        return std::format(R"(its technique "{}" in slot {} {} but doesn't sample the color map)", technique.name, i, use);

                    const auto program = resolvePixelShader(pass);
                    if (!program)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, program.error());

                    const auto output = TraceSamplerChannel(*program, *colorSampler, family.m_coverage_channel);
                    if (!output)
                        return std::format(R"(the pixel shader of its technique "{}" could not be traced: {})", technique.name, output.error());
                    if (blends && !output->m_alpha)
                        return std::format(
                            R"(its technique "{}" in slot {} blends by the source alpha, but its pixel shader's alpha doesn't come from the color map's {} channel)",
                            technique.name,
                            i,
                            "rgba"[family.m_coverage_channel]);
                    if (!blends && !output->m_alpha && !output->m_kill)
                        return std::format(
                            R"(its technique "{}" in slot {} tests the source alpha, but neither its pixel shader's alpha nor a texkill comes from the color map's {} channel)",
                            technique.name,
                            i,
                            "rgba"[family.m_coverage_channel]);
                    if (premultiplied && !verifiedUnpremultiplied && !output->m_color)
                        return std::format(
                            R"(its technique "{}" in slot {} blends premultiplied color, but its pixel shader's color doesn't depend on the color map's {} channel)",
                            technique.name,
                            i,
                            "rgba"[family.m_coverage_channel]);
                }
            }

            return std::nullopt;
        }

        template<typename Techset_t, typename ResolvePixelShader_t>
        std::optional<std::string> CheckSkySampling(const Techset_t& techset, const LitStateRules& rules, const ResolvePixelShader_t& resolvePixelShader)
        {
            for (auto i = 0u; i < rules.m_slots.size(); i++)
            {
                if (rules.m_slots[i] < 0)
                    continue;

                const auto& technique = *techset.techniques[i];
                for (auto p = 0u; p < technique.passCount; p++)
                {
                    if (!rules.m_passes[rules.m_slots[i] + p].m_follows_cull)
                        continue;

                    const auto& pass = technique.passArray[p];
                    std::optional<unsigned> colorSampler;
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        if (pass.args[a].type == 2 && pass.args[a].u.nameHash == COLOR_MAP_HASH)
                            colorSampler = pass.args[a].dest;
                    }
                    if (!colorSampler)
                        return std::format(R"(its technique "{}" in slot {} doesn't sample the color map in pass {})", technique.name, i, p);

                    const auto program = resolvePixelShader(pass);
                    if (!program)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, program.error());

                    const auto type = SamplerTextureType(*program, *colorSampler);
                    if (!type)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, type.error());
                    if (*type != SAMPLER_TEXTURE_CUBE)
                        return std::format(
                            R"(its technique "{}" in slot {} samples the color map as texture type {} in pass {}, while a sky samples a cube map)",
                            technique.name,
                            i,
                            *type,
                            p);

                    auto color = false;
                    for (const auto channel : {0u, 1u, 2u})
                    {
                        const auto output = TraceSamplerChannel(*program, *colorSampler, channel);
                        if (!output)
                            return std::format(R"(the pixel shader of its technique "{}" could not be traced: {})", technique.name, output.error());
                        color |= output->m_color;
                    }
                    if (!color)
                        return std::format(R"(its technique "{}" in slot {} doesn't output the color map's color in pass {})", technique.name, i, p);
                }
            }

            return std::nullopt;
        }

        template<typename Techset_t, typename ResolvePixelShader_t>
        std::optional<std::string> CheckWaterSampling(const Techset_t& techset, const LitStateRules& rules, const ResolvePixelShader_t& resolvePixelShader)
        {
            constexpr unsigned REFLECTION_PROBE_SAMPLER = 1;

            for (auto i = 0u; i < rules.m_slots.size(); i++)
            {
                if (rules.m_slots[i] < 0)
                    continue;

                const auto& technique = *techset.techniques[i];
                for (auto p = 0u; p < technique.passCount; p++)
                {
                    const auto& pass = technique.passArray[p];
                    const auto customSamplers = static_cast<unsigned>(static_cast<unsigned char>(pass.customSamplerFlags));
                    if (!rules.m_passes[rules.m_slots[i] + p].m_follows_cull || !(customSamplers & CUSTOM_SAMPLER_REFLECTION_PROBE_BIT))
                        continue;

                    std::optional<unsigned> waterSampler;
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        if (pass.args[a].type == 2 && pass.args[a].u.nameHash == NORMAL_MAP_HASH)
                            waterSampler = pass.args[a].dest;
                    }
                    if (!waterSampler)
                        return std::format(
                            R"(its technique "{}" in slot {} reflects the probe but doesn't sample the water map in pass {})", technique.name, i, p);

                    const auto program = resolvePixelShader(pass);
                    if (!program)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, program.error());

                    const auto waterType = SamplerTextureType(*program, *waterSampler);
                    if (!waterType)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, waterType.error());
                    if (*waterType != SAMPLER_TEXTURE_2D)
                        return std::format(
                            R"(its technique "{}" in slot {} samples the water map as texture type {} in pass {}, while the water image is a 2D height map)",
                            technique.name,
                            i,
                            *waterType,
                            p);

                    const auto probeType = SamplerTextureType(*program, REFLECTION_PROBE_SAMPLER);
                    if (!probeType)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, probeType.error());
                    if (*probeType != SAMPLER_TEXTURE_CUBE)
                        return std::format(
                            R"(its technique "{}" in slot {} samples the reflection probe as texture type {} in pass {}, while the probe is a cube map)",
                            technique.name,
                            i,
                            *probeType,
                            p);
                }
            }

            return std::nullopt;
        }

        template<typename Techset_t, typename ResolvePixelShader_t>
        std::optional<std::string>
            CheckContribution(const Techset_t& techset,
                              const LitStateRules& rules,
                              const std::span<const unsigned> debugSlots,
                              const LitFamily& family,
                              const ResolvePixelShader_t& resolvePixelShader)
        {
            if (family.m_shading == LitShading::SKY)
                return CheckSkySampling(techset, rules, resolvePixelShader);
            if (family.m_shading == LitShading::WATER)
                return CheckWaterSampling(techset, rules, resolvePixelShader);
            if (family.m_blend != LitBlend::MULTIPLY && family.m_blend != LitBlend::MULTIPLY_2X && family.m_blend != LitBlend::ADD
                && family.m_blend != LitBlend::SCREEN && family.m_blend != LitBlend::ONE_INV_SRC_ALPHA)
                return std::nullopt;

            for (auto i = 0u; i < rules.m_slots.size(); i++)
            {
                if (rules.m_slots[i] < 0 || std::ranges::find(debugSlots, i) != debugSlots.end())
                    continue;
                if constexpr (std::is_same_v<Techset_t, IW3::MaterialTechniqueSet>)
                {
                    if (i == IW3::TECHNIQUE_SHADOWCOOKIE_RECEIVER)
                        continue;
                }

                const auto& technique = *techset.techniques[i];
                for (auto p = 0u; p < technique.passCount; p++)
                {
                    const auto& state = rules.m_passes[rules.m_slots[i] + p];
                    if (((state.m_bits_0 >> 8) & 7u) == 0)
                        continue;

                    const auto& pass = technique.passArray[p];
                    std::optional<unsigned> colorSampler;
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        if (pass.args[a].type == 2 && pass.args[a].u.nameHash == COLOR_MAP_HASH)
                            colorSampler = pass.args[a].dest;
                    }
                    if (!colorSampler)
                        return std::format(R"(its technique "{}" in slot {} doesn't sample the color map in pass {})", technique.name, i, p);

                    const auto program = resolvePixelShader(pass);
                    if (!program)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique.name, program.error());

                    auto color = false;
                    for (const auto channel : {0u, 1u, 2u})
                    {
                        const auto output = TraceSamplerChannel(*program, *colorSampler, channel);
                        if (!output)
                            return std::format(R"(the pixel shader of its technique "{}" could not be traced: {})", technique.name, output.error());
                        color |= output->m_color;
                    }
                    if (!color)
                        return std::format(R"(its technique "{}" in slot {} doesn't output the color map's color in pass {})", technique.name, i, p);

                    const auto alpha = TraceSamplerChannel(*program, *colorSampler, ALPHA_CHANNEL);
                    if (!alpha)
                        return std::format(R"(the pixel shader of its technique "{}" could not be traced: {})", technique.name, alpha.error());
                    if (family.m_blend == LitBlend::MULTIPLY && (alpha->m_color || alpha->m_alpha || alpha->m_kill))
                        return std::format(
                            R"(its technique "{}" in slot {} uses the color map's alpha in pass {}, which a multiplicative material's factor doesn't depend on)",
                            technique.name,
                            i,
                            p);
                    if (family.m_add_without_alpha && alpha->m_color)
                        return std::format(
                            R"(its technique "{}" in slot {} scales the color it adds by the color map's alpha in pass {}, which its family's doesn't)",
                            technique.name,
                            i,
                            p);
                    if ((family.m_blend == LitBlend::ADD || family.m_blend == LitBlend::SCREEN) && !family.m_add_without_alpha && !alpha->m_color)
                        return std::format(
                            R"(its technique "{}" in slot {} adds color that isn't scaled by the color map's alpha in pass {}, which the additive blend relies on)",
                            technique.name,
                            i,
                            p);
                }
            }

            return std::nullopt;
        }

        template<typename Techset_t, typename ResolvePixelShader_t>
        std::optional<std::string>
            CheckFeather(const Techset_t& techset, const LitFamily& family, const unsigned floatZSampler, const ResolvePixelShader_t& resolvePixelShader)
        {
            if (!family.m_feather)
                return std::nullopt;

            for (auto i = 0u; i < std::size(techset.techniques); i++)
            {
                const auto* technique = techset.techniques[i];
                if (!technique || !SamplesTexture(*technique, COLOR_MAP_HASH))
                    continue;

                for (auto p = 0u; p < technique->passCount; p++)
                {
                    const auto& pass = technique->passArray[p];
                    std::optional<unsigned> depthSampler;
                    for (auto a = 0u; a < ArgCount(pass); a++)
                    {
                        if (pass.args[a].type == 4 && pass.args[a].u.codeSampler == floatZSampler)
                            depthSampler = pass.args[a].dest;
                    }
                    if (!depthSampler)
                        return std::format(R"(its technique "{}" in slot {} feathers by depth but doesn't sample the renderer's floatz depth in pass {})",
                                           technique->name,
                                           i,
                                           p);

                    const auto program = resolvePixelShader(pass);
                    if (!program)
                        return std::format(R"(the pixel shader of its technique "{}" could not be read: {})", technique->name, program.error());
                    const auto output = TraceSamplerChannel(*program, *depthSampler, 0);
                    if (!output)
                        return std::format(R"(the pixel shader of its technique "{}" could not be traced: {})", technique->name, output.error());
                    if (!output->m_alpha)
                        return std::format(
                            R"(its technique "{}" in slot {} samples the floatz depth but doesn't fade its alpha by it in pass {})", technique->name, i, p);
                }
            }

            return std::nullopt;
        }

        std::span<const std::uint32_t> ProgramOf(const auto& shader)
        {
            return {reinterpret_cast<const std::uint32_t*>(shader.prog.loadDef.program), shader.prog.loadDef.programSize};
        }

        unsigned char SortKeyOf(const LitSortKeys& keys, const bool iw4)
        {
            return iw4 ? keys.m_iw4 : keys.m_iw3;
        }

        const char* SortName(const LitSort sort)
        {
            switch (sort)
            {
            case LitSort::OPAQUE_AMBIENT:
                return "opaque ambient";
            case LitSort::OPAQUE:
                return "opaque";
            case LitSort::BLEND_ADDITIVE:
                return "blend / additive";
            case LitSort::WINDOW_INSIDE:
                return "window inside";
            case LitSort::WINDOW_OUTSIDE:
                return "window outside";
            case LitSort::VIEWMODEL_EFFECT:
                return "viewmodel effect";
            case LitSort::VIEWMODEL_LIT:
                return "viewmodel effect";
            case LitSort::SKY:
                return "sky";
            case LitSort::TRANSPARENT_WATER:
                return "transparent water";
            case LitSort::MULTIPLICATIVE:
                return "multiplicative";
            case LitSort::EFFECT_BLEND_ADDITIVE:
                return "blend / additive";
            case LitSort::EFFECT_AUTO:
                return "effect - auto sort";
            case LitSort::AFTER_EFFECTS_MIDDLE:
                return "after effects - middle";
            case LitSort::AFTER_EFFECTS_TOP:
                return "after effects - top";
            case LitSort::NO_CAMERA_WORLD:
            case LitSort::NO_CAMERA_MODEL:
                return "camera region none";
            case LitSort::DECAL_BOTTOM_1:
                return "decal - bottom 1";
            case LitSort::DECAL_BOTTOM_2:
                return "decal - bottom 2";
            case LitSort::DECAL_BOTTOM_3:
                return "decal - bottom 3";
            case LitSort::STATIC_DECAL:
                return "decal - static decal";
            case LitSort::DECAL_MIDDLE_1:
                return "decal - middle 1";
            case LitSort::DECAL_MIDDLE_2:
                return "decal - middle 2";
            case LitSort::DECAL_MIDDLE_3:
                return "decal - middle 3";
            case LitSort::WEAPON_IMPACT:
                return "decal - weapon impact";
            case LitSort::DECAL_TOP_1:
                return "decal - top 1";
            case LitSort::DECAL_TOP_2:
                return "decal - top 2";
            case LitSort::DECAL_TOP_3:
                return "decal - top 3";
            case LitSort::DISTORTION:
                return "distortion";
            }
            return "";
        }

        std::optional<std::string> CheckSort(const unsigned char sortKey, const LitFamily& family, const bool iw4, LitSort& sort)
        {
            for (const auto candidate : family.m_sorts)
            {
                if (SortKeyOf(*std::ranges::find(SORT_KEYS, candidate, &LitSortKeys::m_sort), iw4) == sortKey)
                {
                    sort = candidate;
                    return std::nullopt;
                }
            }

            const auto keyOf = [iw4](const LitSort candidate)
            {
                return SortKeyOf(*std::ranges::find(SORT_KEYS, candidate, &LitSortKeys::m_sort), iw4);
            };
            std::vector<LitSort> layers;
            std::ranges::copy_if(family.m_sorts,
                                 std::back_inserter(layers),
                                 [](const LitSort candidate)
                                 {
                                     return !IsDecalSort(candidate);
                                 });
            const auto decals = std::ranges::any_of(family.m_sorts, IsDecalSort);
            if (layers.size() == 1 || std::ranges::contains(layers, LitSort::OPAQUE))
            {
                std::vector<std::string> named;
                for (const auto layer : layers)
                    named.emplace_back(std::format("the {} one, {}", SortName(layer), keyOf(layer)));
                if (decals)
                    named.emplace_back("a decal one");
                std::string listed;
                for (auto i = 0u; i < named.size(); i++)
                    listed += std::format("{}{}", i == 0 ? "" : i + 1 == named.size() ? ", nor " : ", ", named[i]);
                return std::format("its sort key {} is not {}", sortKey, listed);
            }

            std::string accepted;
            for (auto i = 0u; i < layers.size(); i++)
            {
                const auto* separator = i == 0 ? "" : i + 1 == layers.size() ? " and " : ", ";
                accepted += std::format("{}{} ({})", separator, SortName(layers[i]), keyOf(layers[i]));
            }
            return std::format("its sort key {} is not one of the translucent ones, {}{}", sortKey, accepted, decals ? ", nor a decal one" : "");
        }

        unsigned char GameFlagsOf(const LitFamily& family, const bool iw4)
        {
            return iw4 ? family.m_iw4_game_flags : family.m_iw3_game_flags;
        }

        unsigned char NoMarksFlagsOf(const bool iw4)
        {
            return iw4 ? IW4_NO_MARKS_GAME_FLAGS : NO_MARKS_GAME_FLAG;
        }

        std::string NoMarksFlagsName(const bool iw4)
        {
            return iw4 ? std::format("the no-marks flags {:#x} and {:#x}", IW4_NO_MARKS_GAME_FLAGS & ~NO_MARKS_GAME_FLAG, NO_MARKS_GAME_FLAG)
                       : std::format("the no-marks flag {:#x}", NO_MARKS_GAME_FLAG);
        }

        template<typename Material_t> bool HasGameFlagsOf(const Material_t& material, const LitFamily& family, const bool iw4)
        {
            return (material.info.gameFlags & ~NoMarksFlagsOf(iw4)) == GameFlagsOf(family, iw4);
        }

        template<typename Material_t>
        std::optional<std::string> CheckCommonFields(const Material_t& material, const LitFamily& family, const bool iw4, LitSort& sort)
        {
            if (!HasGameFlagsOf(material, family, iw4))
                return std::format(
                    "its game flags {:#x} are not {:#x}, with or without {}", material.info.gameFlags, GameFlagsOf(family, iw4), NoMarksFlagsName(iw4));
            if (auto error = CheckSort(material.info.sortKey, family, iw4, sort))
                return error;
            if (!family.m_atlas && (material.info.textureAtlasRowCount != 1 || material.info.textureAtlasColumnCount != 1))
                return "it has a texture atlas";
            if (material.info.textureAtlasRowCount == 0 || material.info.textureAtlasColumnCount == 0)
                return "its texture atlas has no rows or no columns";
            return std::nullopt;
        }

        bool MatchStates(const StateTable& states, const LitFamily& family, const LitStateRules& rules, LitProperties& properties)
        {
            const auto authorsAlphaTest = AuthorsAlphaTest(rules);
            const auto authorsDepthWrite = AuthorsDepthWrite(rules);
            const auto authorsDepthTest = AuthorsDepthTest(rules);
            for (const auto cull : rules.m_culls)
            {
                for (const auto alphaTest : {family.m_alpha_test, LitAlphaTest::GE128})
                {
                    if (!authorsAlphaTest && alphaTest != family.m_alpha_test)
                        continue;
                    for (const auto depthWrite : {false, true})
                    {
                        if (!authorsDepthWrite && depthWrite)
                            continue;
                        for (const auto polygonOffset : {LitPolygonOffset::NONE, LitPolygonOffset::STATIC_DECAL, LitPolygonOffset::WEAPON_IMPACT})
                        {
                            for (const auto depthTest :
                                 {LitDepthTest::LESS_EQUAL, LitDepthTest::LESS, LitDepthTest::EQUAL, LitDepthTest::ALWAYS, LitDepthTest::DISABLED})
                            {
                                if (!authorsDepthTest && depthTest != LitDepthTest::LESS_EQUAL)
                                    continue;
                                if (SameStates(states, DeriveStates(rules, cull, alphaTest, depthWrite, polygonOffset, depthTest)))
                                {
                                    properties.m_cull = cull;
                                    properties.m_alpha_test = alphaTest;
                                    properties.m_depth_write = depthWrite;
                                    properties.m_polygon_offset = polygonOffset;
                                    properties.m_depth_test = depthTest;
                                    return true;
                                }
                            }
                        }
                    }
                }
            }
            return false;
        }

        std::string StatesError(const LitFamily& family, const LitStateRules& rules)
        {
            if (family.m_shading == LitShading::SHADOW_CASTER)
                return std::format("its render states are not the {}shadow caster ones of its technique set",
                                   family.m_alpha_test == LitAlphaTest::GE128 ? "alpha-tested " : "");

            const char* kind = "opaque";
            if (family.m_blend == LitBlend::BLEND)
                kind = "blended";
            else if (family.m_blend == LitBlend::MULTIPLY || family.m_blend == LitBlend::MULTIPLY_2X)
                kind = "multiplicative";
            else if (family.m_blend == LitBlend::ADD)
                kind = "additive";
            else if (family.m_blend == LitBlend::SCREEN)
                kind = "screen";
            else if (family.m_blend == LitBlend::ONE_INV_SRC_ALPHA)
                kind = "one, inverse source alpha";
            else if (family.m_blend == LitBlend::SRC_ALPHA_ONE)
                kind = "source alpha, one";
            else if (family.m_alpha_test == LitAlphaTest::GE128)
                kind = "alpha-tested";

            const auto back = std::ranges::find(rules.m_culls, LitCull::BACK) != rules.m_culls.end();
            const auto none = std::ranges::find(rules.m_culls, LitCull::NONE) != rules.m_culls.end();
            const char* culls = back && none ? "back or no culling" : back ? "back culling" : "no culling";

            const char* variants = "";
            if (AuthorsDepthWrite(rules) && AuthorsAlphaTest(rules))
                variants = ", with or without depth writes and the GE128 alpha test";
            else if (AuthorsAlphaTest(rules))
                variants = ", with or without the GE128 alpha test";
            else if (AuthorsDepthWrite(rules))
                variants = ", with or without depth writes";
            else if (AuthorsDepthTest(rules))
                variants = ", with any depth test";

            return std::format(
                "its render states are not the {} ones of its technique set with {}{}, with no polygon offset or a decal one", kind, culls, variants);
        }

        template<typename Material_t, typename Techset_t, typename StateFlags_t, typename CameraRegion_t>
        std::expected<LitProperties, std::string> RecoverFamily(const Material_t& material,
                                                                const Techset_t& techset,
                                                                const LitFamily& family,
                                                                const bool iw4,
                                                                const size_t slotCount,
                                                                const StateFlags_t& stateFlags,
                                                                const CameraRegion_t& cameraRegion)
        {
            LitSort sort{};
            if (auto error = CheckCommonFields(material, family, iw4, sort))
                return std::unexpected(std::move(*error));

            auto properties = RecoverCommon(family,
                                            iw4,
                                            iw4 ? family.m_iw4_detail_semantic : family.m_iw3_detail_semantic,
                                            material.textureTable,
                                            material.textureCount,
                                            material.constantTable,
                                            material.constantCount,
                                            material.info.surfaceTypeBits,
                                            IW3_SURFACE_TYPE_COUNT);
            if (!properties)
                return properties;

            if (family.m_specular)
            {
                const auto& env = material.constantTable[family.m_detail ? 1 : 0].literal;
                if (iw4)
                {
                    if (family.m_skin && env.w != IW3_SKIN_PROBE_SCALE)
                        return std::unexpected(
                            std::format("its envMapParms w {} is not the reflection probe scale {} of the IW3 skin shading", env.w, IW3_SKIN_PROBE_SCALE));
                    properties->m_specular = SpecularParameters{.m_min = env.x, .m_max = env.y, .m_exponent = env.z};
                }
                else
                {
                    const auto sunSpecularScale = family.m_flag ? IW3_FLAG_SUN_SPECULAR_SCALE : IW3_SUN_SPECULAR_SCALE;
                    if (env.w != sunSpecularScale)
                        return std::unexpected(std::format("its envMapParms w {} is not the {} the material template writes", env.w, sunSpecularScale));
                    properties->m_specular = SpecularParameters{.m_min = env.x / IW3_ENV_MAP_SCALE, .m_max = env.y / IW3_ENV_MAP_SCALE, .m_exponent = env.z};
                }
            }

            if (family.m_shading == LitShading::WATER)
            {
                const auto& env = material.constantTable[0].literal;
                const auto& color = material.constantTable[1].literal;
                if (!iw4 && env.w != WATER_SUN_INTENSITY)
                    return std::unexpected(
                        std::format("its envMapParms w {} is not the sun intensity {} the water template writes", env.w, WATER_SUN_INTENSITY));
                if (color.w != 1.0f)
                    return std::unexpected(std::format("its waterColor alpha {} is not the 1 the water template writes", color.w));
                properties->m_specular = SpecularParameters{.m_min = env.x, .m_max = env.y, .m_exponent = env.z};
                if (iw4)
                    properties->m_water_color = std::array{LinearToSrgb(color.x), LinearToSrgb(color.y), LinearToSrgb(color.z)};
                else
                    properties->m_water_color = std::array{color.x, color.y, color.z};
            }

            const auto& rules = iw4 ? *family.m_iw4_rules : *family.m_iw3_rules;
            const auto states = StatesOf(material, slotCount);
            properties->m_sort = sort;
            properties->m_no_marks = (material.info.gameFlags & NoMarksFlagsOf(iw4)) != 0;
            properties->m_atlas_rows = material.info.textureAtlasRowCount;
            properties->m_atlas_columns = material.info.textureAtlasColumnCount;
            if (!MatchStates(states, family, rules, *properties))
                return std::unexpected(StatesError(family, rules));
            if (properties->m_polygon_offset != LitPolygonOffset::NONE && !IsDecalSort(sort))
                return std::unexpected(std::format("it has a polygon offset but its sort key {} is not a decal one", material.info.sortKey));

            if (material.stateFlags != stateFlags(techset, states) || material.cameraRegion != cameraRegion(techset, material.info.sortKey))
                return std::unexpected(iw4 ? "its state flags and camera region are not those of its technique set"
                                           : "its state flags and camera region are not those the linker derives");

            return properties;
        }

        bool ReadsSunFog(const IW4::MaterialTechnique& technique)
        {
            for (auto p = 0u; p < technique.passCount; p++)
            {
                const auto& pass = technique.passArray[p];
                for (auto a = 0u; a < ArgCount(pass); a++)
                {
                    const auto& arg = pass.args[a];
                    if ((arg.type == IW4::MTL_ARG_CODE_VERTEX_CONST || arg.type == IW4::MTL_ARG_CODE_PIXEL_CONST)
                        && arg.u.codeConst.index >= IW4::CONST_SRC_CODE_FOG_SUN_CONSTS && arg.u.codeConst.index <= IW4::CONST_SRC_CODE_FOG_SUN_DIR)
                        return true;
                }
            }
            return false;
        }

        template<typename Families_t> const LitFamily* FindFamily(const Families_t& families, const char* techsetName, const bool iw4)
        {
            if (!techsetName)
                return nullptr;

            const auto family = std::ranges::find_if(families,
                                                     [techsetName, iw4](const LitFamily& candidate)
                                                     {
                                                         return (iw4 || !candidate.m_from_iw4_only)
                                                                && std::strcmp(iw4 ? candidate.m_iw4_techset : candidate.m_iw3_techset, techsetName) == 0;
                                                     });
            return family == families.end() ? nullptr : &*family;
        }

        template<typename Material_t, typename Techset_t>
        std::expected<LitProperties, std::string>
            RecoverCandidates(const Material_t& material, const Techset_t& techset, const std::span<const LitFamily* const> candidates, const bool iw4)
        {
            std::vector<std::pair<const LitFamily*, std::string>> errors;
            for (const auto* family : candidates)
            {
                auto properties = RecoverLit(material, techset, *family);
                if (properties)
                    return properties;
                errors.emplace_back(family, std::move(properties).error());
            }

            if (errors.empty())
                return std::unexpected(std::format("its technique set has no {} counterpart", iw4 ? "IW3" : "IW4"));
            if (errors.size() == 1)
                return std::unexpected(std::move(errors.front().second));

            std::vector<std::pair<const LitFamily*, std::string>> flagged;
            for (auto& [family, error] : errors)
            {
                if (HasGameFlagsOf(material, *family, iw4))
                    flagged.emplace_back(family, std::move(error));
            }

            if (flagged.size() == 1)
                return std::unexpected(std::move(flagged.front().second));

            if (flagged.empty())
            {
                std::vector<unsigned char> flags;
                for (const auto& [family, error] : errors)
                {
                    const auto familyFlags = iw4 ? family->m_iw4_game_flags : family->m_iw3_game_flags;
                    if (std::ranges::find(flags, familyFlags) == flags.end())
                        flags.emplace_back(familyFlags);
                }
                std::string accepted;
                for (const auto value : flags)
                    accepted += std::format("{}{:#x}", accepted.empty() ? "" : ", ", value);
                return std::unexpected(std::format("its game flags {:#x} are {} {}, with or without {}",
                                                   material.info.gameFlags,
                                                   flags.size() == 1 ? "not" : "none of",
                                                   accepted,
                                                   NoMarksFlagsName(iw4)));
            }

            std::string message = std::format("it matches none of the {} counterparts of its technique set:", iw4 ? "IW3" : "IW4");
            for (const auto& [family, error] : flagged)
                message += std::format(R"( for "{}", {};)", iw4 ? family->m_iw3_techset : family->m_iw4_techset, error);
            message.pop_back();
            return std::unexpected(std::move(message));
        }
    } // namespace

    std::vector<const LitFamily*> FindIw3LitFamilies(const char* techsetName)
    {
        std::vector<const LitFamily*> families;
        if (!techsetName)
            return families;
        for (const auto& family : LIT_MODEL_FAMILIES)
        {
            if (!family.m_from_iw4_only && std::strcmp(family.m_iw3_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        for (const auto& family : LIT_WORLD_FAMILIES)
        {
            if (!family.m_from_iw4_only && std::strcmp(family.m_iw3_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        for (const auto& family : LIT_EFFECT_FAMILIES)
        {
            if (!family.m_from_iw4_only && std::strcmp(family.m_iw3_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        return families;
    }

    const LitFamily* FindIw3LitFamily(const char* techsetName)
    {
        if (const auto* family = FindFamily(LIT_MODEL_FAMILIES, techsetName, false))
            return family;
        if (const auto* family = FindFamily(LIT_WORLD_FAMILIES, techsetName, false))
            return family;
        return FindFamily(LIT_EFFECT_FAMILIES, techsetName, false);
    }

    std::vector<const LitFamily*> FindIw4LitFamilies(const char* techsetName)
    {
        std::vector<const LitFamily*> families;
        if (!techsetName)
            return families;
        for (const auto& family : LIT_MODEL_FAMILIES)
        {
            if (std::strcmp(family.m_iw4_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        for (const auto& family : LIT_WORLD_FAMILIES)
        {
            if (std::strcmp(family.m_iw4_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        for (const auto& family : LIT_EFFECT_FAMILIES)
        {
            if (std::strcmp(family.m_iw4_techset, techsetName) == 0)
                families.emplace_back(&family);
        }
        return families;
    }

    const LitFamily* FindIw4LitFamily(const char* techsetName)
    {
        if (const auto* family = FindFamily(LIT_MODEL_FAMILIES, techsetName, true))
            return family;
        if (const auto* family = FindFamily(LIT_WORLD_FAMILIES, techsetName, true))
            return family;
        return FindFamily(LIT_EFFECT_FAMILIES, techsetName, true);
    }

    const char* LitNamePrefix(const LitFamily& family)
    {
        if (family.m_geometry == LitGeometry::CODE)
            return "";
        return family.m_geometry == LitGeometry::WORLD ? "wc/" : "mc/";
    }

    std::expected<unsigned char, std::string> Iw4FogTypes(const IW4::MaterialTechniqueSet& techset, const AssetLookup& lookup)
    {
        auto pairs = 0u;
        auto differing = 0u;
        auto plainSunFog = false;
        auto dfogSunFog = false;
        for (unsigned slot = IW4::TECHNIQUE_EMISSIVE; slot < IW4::TECHNIQUE_LIT_END; slot += 2)
        {
            const auto* plain = techset.techniques[slot];
            const auto* dfog = techset.techniques[slot + 1];
            if (!plain && !dfog)
                continue;
            if (!plain || !dfog)
                return std::unexpected(std::format("it fills only one of the technique slots {} and {}", slot, slot + 1));

            pairs++;
            plainSunFog |= ReadsSunFog(*plain);
            dfogSunFog |= ReadsSunFog(*dfog);
            if (plain == dfog)
                continue;
            const auto plainDigest = TechniqueDigest(*plain, lookup);
            if (!plainDigest)
                return std::unexpected(plainDigest.error());
            const auto dfogDigest = TechniqueDigest(*dfog, lookup);
            if (!dfogDigest)
                return std::unexpected(dfogDigest.error());
            if (*plainDigest != *dfogDigest)
                differing++;
        }

        if (differing == 0 && !plainSunFog && !dfogSunFog)
            return static_cast<unsigned char>(1);
        if (differing == 0 && plainSunFog && dfogSunFog)
            return static_cast<unsigned char>(2);
        if (differing > 0 && !plainSunFog && dfogSunFog)
            return static_cast<unsigned char>(3);
        return std::unexpected(std::format("its {} fog technique pairs are none of the three forms the map compiler builds", pairs));
    }

    unsigned AcceptedWorldFogTypes(const LitFamily& family, const unsigned char fogTypes)
    {
        if (fogTypes == 3 || (fogTypes == 1 && !family.m_sun_fog))
            return ALL_WORLD_FOG_TYPES;
        return 1u << fogTypes;
    }

    std::string DescribeWorldFogTypes(const unsigned accepted)
    {
        std::string text;
        for (auto fogTypes = 1u; fogTypes <= 3u; fogTypes++)
        {
            if (accepted & (1u << fogTypes))
                text += std::format("{}{}", text.empty() ? "" : " or ", fogTypes);
        }
        return text;
    }

    LitWorldRequirements Iw3WorldRequirements(const IW3::MaterialTechniqueSet& techset, const LitProperties& properties)
    {
        return WorldRequirementsOf(techset, properties);
    }

    std::expected<LitWorldRequirements, std::string>
        Iw4WorldRequirements(const IW4::MaterialTechniqueSet& techset, const LitProperties& properties, const AssetLookup& lookup)
    {
        auto requirements = WorldRequirementsOf(techset, properties);
        const auto fogTypes = Iw4FogTypes(techset, lookup);
        if (!fogTypes)
            return std::unexpected(fogTypes.error());
        requirements.m_fog_types = *fogTypes;
        requirements.m_accepted_fog_types = AcceptedWorldFogTypes(*properties.m_family, *fogTypes);
        return requirements;
    }

    StateTable Iw3LitStates(const LitFamily& family,
                            const LitCull cull,
                            const LitAlphaTest alphaTest,
                            const bool depthWrite,
                            const LitPolygonOffset polygonOffset,
                            const LitDepthTest depthTest)
    {
        return DeriveStates(*family.m_iw3_rules, cull, alphaTest, depthWrite, polygonOffset, depthTest);
    }

    StateTable Iw4LitStates(const LitFamily& family,
                            const LitCull cull,
                            const LitAlphaTest alphaTest,
                            const bool depthWrite,
                            const LitPolygonOffset polygonOffset,
                            const LitDepthTest depthTest)
    {
        return DeriveStates(*family.m_iw4_rules, cull, alphaTest, depthWrite, polygonOffset, depthTest);
    }

    StateTable Iw3LitStates(const LitProperties& properties)
    {
        return Iw3LitStates(
            *properties.m_family, properties.m_cull, properties.m_alpha_test, properties.m_depth_write, properties.m_polygon_offset, properties.m_depth_test);
    }

    StateTable Iw4LitStates(const LitProperties& properties)
    {
        return Iw4LitStates(
            *properties.m_family, properties.m_cull, properties.m_alpha_test, properties.m_depth_write, properties.m_polygon_offset, properties.m_depth_test);
    }

    unsigned char Iw3SortKey(const LitProperties& properties)
    {
        return std::ranges::find(SORT_KEYS, properties.m_sort, &LitSortKeys::m_sort)->m_iw3;
    }

    unsigned char Iw4SortKey(const LitProperties& properties)
    {
        return std::ranges::find(SORT_KEYS, properties.m_sort, &LitSortKeys::m_sort)->m_iw4;
    }

    unsigned char Iw3GameFlags(const LitProperties& properties)
    {
        return properties.m_family->m_iw3_game_flags | (properties.m_no_marks ? NO_MARKS_GAME_FLAG : 0u);
    }

    unsigned char Iw4GameFlags(const LitProperties& properties)
    {
        return properties.m_family->m_iw4_game_flags | (properties.m_no_marks ? NO_MARKS_GAME_FLAG : 0u);
    }

    unsigned char Iw3StateFlags(const IW3::MaterialTechniqueSet& techset, const StateTable& states)
    {
        static constexpr std::array<unsigned, 14> LIT_SLOTS{7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
        unsigned char flags = 0;
        if (const auto cull = ConsensusCull(states, LIT_SLOTS))
        {
            if (*cull == CULL_BACK)
                flags |= 0x1;
            else if (*cull == CULL_FRONT)
                flags |= 0x2;
        }

        flags |= CommonStateFlags(states, IW3::TECHNIQUE_UNLIT);

        if (techset.techniques[IW3::TECHNIQUE_BUILD_SHADOWMAP_DEPTH])
        {
            const auto shadowCull = Cull(states.m_bits[states.m_entries[IW3::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]]);
            if (shadowCull == CULL_BACK)
                flags |= 0x40;
            else if (shadowCull == CULL_FRONT)
                flags |= 0x80;
        }

        return flags;
    }

    unsigned char Iw4StateFlags(const IW4::MaterialTechniqueSet& techset, const StateTable& states)
    {
        std::vector<unsigned> cullSlots{IW4::TECHNIQUE_UNLIT};
        for (auto slot = 9u; slot <= 36u; slot++)
            cullSlots.emplace_back(slot);

        unsigned char flags = 0;
        auto cull = ConsensusCull(states, cullSlots);
        if (!cull)
            cull = ConsensusCull(states, std::array{0u});
        if (cull && *cull == CULL_BACK)
            flags |= 0x1;

        auto usesModelLighting = false;
        for (const auto* technique : techset.techniques)
        {
            if (!technique)
                continue;
            for (auto p = 0u; p < technique->passCount; p++)
            {
                const auto& pass = technique->passArray[p];
                const auto argCount = static_cast<unsigned>(pass.perPrimArgCount) + pass.perObjArgCount + pass.stableArgCount;
                for (auto a = 0u; a < argCount; a++)
                {
                    if (pass.args[a].type == 4 && pass.args[a].u.codeSampler == IW4::TEXTURE_SRC_CODE_MODEL_LIGHTING)
                        usesModelLighting = true;
                }
            }
        }
        if (!usesModelLighting)
            flags |= 0x2;

        flags |= CommonStateFlags(states, IW4::TECHNIQUE_UNLIT);

        if (techset.techniques[IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]
            && Cull(states.m_bits[states.m_entries[IW4::TECHNIQUE_BUILD_SHADOWMAP_DEPTH]]) == CULL_BACK)
            flags |= 0x40;

        return flags;
    }

    unsigned char Iw3CameraRegion(const IW3::MaterialTechniqueSet& techset, const unsigned char sortKey)
    {
        if (techset.techniques[IW3::TECHNIQUE_LIT])
            return sortKey >= 24 ? IW3::CAMERA_REGION_DECAL : IW3::CAMERA_REGION_LIT;
        if (techset.techniques[IW3::TECHNIQUE_EMISSIVE])
            return IW3::CAMERA_REGION_EMISSIVE;
        return IW3::CAMERA_REGION_NONE;
    }

    unsigned char Iw4CameraRegion(const IW4::MaterialTechniqueSet& techset, const unsigned char sortKey)
    {
        if (techset.techniques[IW4::TECHNIQUE_LIT])
            return sortKey <= 5 ? IW4::CAMERA_REGION_LIT_OPAQUE : IW4::CAMERA_REGION_LIT_TRANS;
        if (techset.techniques[IW4::TECHNIQUE_EMISSIVE])
            return IW4::CAMERA_REGION_EMISSIVE;
        return IW4::CAMERA_REGION_NONE;
    }

    std::array<float, 4> Iw3EnvMapParms(const LitFamily& family, const SpecularParameters& specular)
    {
        return {specular.m_min * IW3_ENV_MAP_SCALE,
                specular.m_max * IW3_ENV_MAP_SCALE,
                specular.m_exponent,
                family.m_flag ? IW3_FLAG_SUN_SPECULAR_SCALE : IW3_SUN_SPECULAR_SCALE};
    }

    std::array<float, 4> Iw4EnvMapParms(const LitFamily& family, const SpecularParameters& specular)
    {
        return {specular.m_min, specular.m_max, specular.m_exponent, family.m_skin ? IW3_SKIN_PROBE_SCALE : IW4_ENV_MAP_W};
    }

    std::array<float, 4> Iw3WaterEnvMapParms(const SpecularParameters& specular)
    {
        return {specular.m_min, specular.m_max, specular.m_exponent, WATER_SUN_INTENSITY};
    }

    std::array<float, 4> Iw4WaterEnvMapParms(const SpecularParameters& specular)
    {
        return {specular.m_min, specular.m_max, specular.m_exponent, WATER_SUN_INTENSITY};
    }

    std::array<float, 4> Iw3WaterColor(const std::array<float, 3>& color)
    {
        return {color[0], color[1], color[2], 1.0f};
    }

    std::array<float, 4> Iw4WaterColor(const std::array<float, 3>& color)
    {
        return {SrgbToLinear(color[0]), SrgbToLinear(color[1]), SrgbToLinear(color[2]), 1.0f};
    }

    unsigned char LitTextureSemantic(const unsigned nameHash, const unsigned char detailSemantic)
    {
        switch (nameHash)
        {
        case SPECULAR_MAP_HASH:
            return 8;
        case NORMAL_MAP_HASH:
            return 5;
        case DETAIL_MAP_HASH:
            return detailSemantic;
        default:
            return 2;
        }
    }

    std::array<float, 4> DetailScaleConstant(const std::array<float, 2>& scale)
    {
        return {scale[0], scale[1], 0.0f, 0.0f};
    }

    std::expected<LitProperties, std::string> RecoverLit(const IW3::Material& material, const IW3::MaterialTechniqueSet& techset, const LitFamily& family)
    {
        return RecoverFamily(material, techset, family, false, IW3::TECHNIQUE_COUNT, Iw3StateFlags, Iw3CameraRegion);
    }

    std::expected<LitProperties, std::string> RecoverLit(const IW4::Material& material, const IW4::MaterialTechniqueSet& techset, const LitFamily& family)
    {
        return RecoverFamily(material, techset, family, true, IW4::TECHNIQUE_COUNT, Iw4StateFlags, Iw4CameraRegion);
    }

    std::expected<LitProperties, std::string>
        RecoverLit(const IW3::Material& material, const IW3::MaterialTechniqueSet& techset, const std::span<const LitFamily* const> candidates)
    {
        return RecoverCandidates(material, techset, candidates, false);
    }

    std::expected<LitProperties, std::string>
        RecoverLit(const IW4::Material& material, const IW4::MaterialTechniqueSet& techset, const std::span<const LitFamily* const> candidates)
    {
        return RecoverCandidates(material, techset, candidates, true);
    }

    std::optional<std::string> CheckLitTechset(const IW3::MaterialTechniqueSet& techset, const LitFamily& family)
    {
        const auto& rules = *family.m_iw3_rules;
        if (auto error = CheckLighting(techset, family, IW3::TECHNIQUE_LIT, IW3::TECHNIQUE_LIT_OMNI_SHADOW))
            return error;
        if (auto error = CheckSlotsAndArguments(techset, rules, family))
            return error;
        const auto resolve = [](const IW3::MaterialPass& pass) -> std::expected<std::span<const std::uint32_t>, std::string>
        {
            if (!pass.pixelShader || !pass.pixelShader->prog.loadDef.program)
                return std::unexpected("it has no program");
            return ProgramOf(*pass.pixelShader);
        };
        const auto digest = TechsetDigest(techset);
        if (!digest)
            return digest.error();
        const auto verifiedUnpremultiplied = std::ranges::find(family.m_iw3_unpremultiplied_digests, *digest) != family.m_iw3_unpremultiplied_digests.end();
        if (family.m_shading != LitShading::DISTORTION)
        {
            if (auto error = CheckCoverage(techset, rules, IW3_DEBUG_BUMPMAP_SLOTS, family, verifiedUnpremultiplied, resolve))
                return error;
            if (auto error = CheckContribution(techset, rules, IW3_DEBUG_BUMPMAP_SLOTS, family, resolve))
                return error;
        }
        if (auto error = CheckFeather(techset, family, IW3::TEXTURE_SRC_CODE_FLOATZ, resolve))
            return error;

        if (std::ranges::find(family.m_iw3_digests, *digest) == family.m_iw3_digests.end())
            return std::format("it is not the stock implementation (digest {})", *digest);

        return std::nullopt;
    }

    std::optional<std::string> CheckLitTechset(const IW4::MaterialTechniqueSet& techset, const LitFamily& family, const AssetLookup& lookup)
    {
        const auto& rules = *family.m_iw4_rules;
        if (auto error = CheckLighting(techset, family, IW4::TECHNIQUE_LIT, IW4::TECHNIQUE_LIT_OMNI_SHADOW_DFOG))
            return error;
        if (auto error = CheckSlotsAndArguments(techset, rules, family))
            return error;
        const auto resolve = [&lookup](const IW4::MaterialPass& pass) -> std::expected<std::span<const std::uint32_t>, std::string>
        {
            const auto* shader = pass.pixelShader;
            if (shader && shader->name && shader->name[0] == ',')
            {
                const auto* resolved = lookup(IW4::ASSET_TYPE_PIXELSHADER, shader->name + 1);
                if (!resolved)
                    return std::unexpected(std::format(R"("{}" is in none of the zones it was looked up in)", shader->name + 1));
                shader = static_cast<const IW4::MaterialPixelShader*>(resolved->m_ptr);
            }
            if (!shader || !shader->prog.loadDef.program)
                return std::unexpected("it has no program");
            return ProgramOf(*shader);
        };
        const auto digest = TechsetDigest(techset, lookup);
        if (!digest)
            return digest.error();
        const auto verifiedUnpremultiplied = std::ranges::find(family.m_iw4_unpremultiplied_digests, *digest) != family.m_iw4_unpremultiplied_digests.end();
        if (family.m_shading != LitShading::DISTORTION)
        {
            if (auto error = CheckCoverage(techset, rules, IW4_DEBUG_BUMPMAP_SLOTS, family, verifiedUnpremultiplied, resolve))
                return error;
            if (auto error = CheckContribution(techset, rules, IW4_DEBUG_BUMPMAP_SLOTS, family, resolve))
                return error;
        }
        if (auto error = CheckFeather(techset, family, IW4::TEXTURE_SRC_CODE_FLOATZ, resolve))
            return error;

        if (std::ranges::find(family.m_iw4_digests, *digest) == family.m_iw4_digests.end())
            return std::format("it is not the stock implementation (digest {})", *digest);

        return std::nullopt;
    }
} // namespace porting::iw3_iw4
