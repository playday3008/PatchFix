#pragma once

#include <array>

// The game's vector types, which structs.hpp uses in place of the reflected ones so that the
// plugin's math works on them directly.
namespace games::nfs::rivals {
    /// Frostbite `LinearTransform`: three basis rows (right, up, forward) and a translation row,
    /// each a 16-byte vector whose fourth lane is padding. Same layout as an entity's root
    /// transform in its component collection.
    struct alignas(16) LinearTransform {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::array<float, 4> right {};
        std::array<float, 4> up {};
        std::array<float, 4> forward {};
        std::array<float, 4> trans {};
        // NOLINTEND(misc-non-private-member-variables-in-classes)
    };
    static_assert(sizeof(LinearTransform) == 64);

    /// A 16-byte vector as the engine stores velocities and accelerations; the fourth lane is
    /// padding.
    struct alignas(16) Vector4 {
        // NOLINTNEXTLINE(misc-non-private-member-variables-in-classes)
        std::array<float, 4> xyzw {};
    };
} // namespace games::nfs::rivals
