#include "release.hpp"
#include "xmb_build.h"

namespace mb {
// Production pin is linked into the host. Only the offline test executable
// substitutes this translation unit, never the installed application.
UpdatePublicKey const& update_public_key() {
    static constexpr UpdatePublicKey key=XMB_UPDATE_PUBLIC_KEY;
    return key;
}
} // namespace mb
