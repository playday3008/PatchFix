#include "games/ac/syndicate/registry.hpp"

namespace games::ac::syndicate {
    auto registry() -> SyndicateRegistry & {
        static SyndicateRegistry instance;
        return instance;
    }
} // namespace games::ac::syndicate
