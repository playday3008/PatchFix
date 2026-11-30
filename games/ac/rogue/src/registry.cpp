#include "games/ac/rogue/registry.hpp"

namespace games::ac::rogue {
    auto registry() -> RogueRegistry & {
        static RogueRegistry instance;
        return instance;
    }
} // namespace games::ac::rogue
