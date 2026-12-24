#include "games/nfs/rivals/registry.hpp"

namespace games::nfs::rivals {
    auto registry() -> RivalsRegistry & {
        static RivalsRegistry instance;
        return instance;
    }
} // namespace games::nfs::rivals
