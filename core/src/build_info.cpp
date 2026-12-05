#include "kw/build_info.hpp"

namespace kw {

const BuildInfo& build_info() {
    static const BuildInfo info{KW_VERSION, KW_DRIVER_VERSION, KW_CONTROL_PROTOCOL, KW_MODULE_ABI_VERSION,
                                KW_RELEASE_PUBKEY};
    return info;
}

}  // namespace kw
