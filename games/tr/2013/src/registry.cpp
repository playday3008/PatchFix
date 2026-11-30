#include "games/tr/2013/registry.hpp"

namespace games::tr::tr2013 {
    auto registry() -> TR2013Registry & {
        static TR2013Registry instance;
        return instance;
    }
} // namespace games::tr::tr2013
