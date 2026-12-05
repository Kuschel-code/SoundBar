#include "sb/build_info.hpp"

namespace sb {

const BuildInfo& build_info() {
    static const BuildInfo info{SB_VERSION, SB_DRIVER_VERSION, SB_CONTROL_PROTOCOL, SB_MODULE_ABI_VERSION,
                                SB_RELEASE_PUBKEY};
    return info;
}

}  // namespace sb
