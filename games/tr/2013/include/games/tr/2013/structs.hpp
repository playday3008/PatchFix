#pragma once

#include <cstddef>

#include <array>

namespace games::tr::tr2013 {
    /// Vtable of the settings object (`nx::NxSettingsImpl`). Only the slots the plugin calls are
    /// named.
    struct SettingsVtable {
        /// __thiscall set_int(name, category, value), which writes
        /// HKCU/Software/Crystal Dynamics/Tomb Raider/<category> and updates the cached value.
        /// Category 0 is the root key. __fastcall with an unused edx matches it: this in ecx,
        /// callee pops the rest.
        using SetInt =
            bool(__fastcall *)(void *self, void *edx, const char *name, int category, int value);

        std::array<const void *, 16> _pad00;
        SetInt                       set_int; ///< +0x40
    };
    static_assert(0x40 == offsetof(SettingsVtable, set_int));

    /// Settings object (`nx::NxSettingsImpl`), returned by the game's settings getter.
    struct Settings {
        const SettingsVtable *vtable; ///< +0x00
    };
} // namespace games::tr::tr2013
