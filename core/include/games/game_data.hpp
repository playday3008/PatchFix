#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <concepts>
#include <optional>
#include <string_view>
#include <utility>

namespace games {
    /// One signature to resolve at startup. `games::run()` scans the game's code for `bytes` and
    /// stores the match plus `offset` in `field`; a signature that matches zero or several times
    /// leaves `field` empty and is logged under `name`. Several entries may name the same `field`
    /// as alternatives for different builds; the first that resolves wins (`resolve_scan_entries`).
    template<typename Addrs>
    struct ScanEntry {
        /// Signature name, shown in the scan log and when the registry reports a missing optional
        /// pattern.
        std::string_view name;
        /// Member of `Addrs` that receives the resolved address.
        std::optional<std::uintptr_t> Addrs::*field;
        /// Signed byte offset added to the start of the match, so the address may point inside the
        /// signature.
        std::ptrdiff_t offset {};
        /// Hex byte pattern in Hooking.Patterns syntax, where `?` matches any byte.
        std::string_view bytes;
    };

    /// The `bytes` of the first entry named `name` in `entries`; names need not be unique (AC
    /// Rogue repeats some). An unknown name is not a constant expression, so a `static_assert`
    /// that names a missing signature fails the build.
    template<typename Addrs, std::size_t N>
    consteval auto scan_bytes(const std::array<ScanEntry<Addrs>, N> &entries, std::string_view name)
        -> std::string_view {
        for (const auto &entry : entries) {
            if (entry.name == name) {
                return entry.bytes;
            }
        }
        std::unreachable();
    }

    /// Per-game constants, signatures and resolved addresses, specialized once per game
    /// tag. `ValidGameData` lists the members every specialization must provide.
    template<typename GameTag>
    struct game_data;

    /// Satisfied when `game_data<G>` declares both `vmprotect` and `vmp_section_prefix`. A packed
    /// game must declare the section-name prefix its packer emits, so the bypass never has
    /// to guess which sections belong to the packer.
    template<typename G>
    concept HasVmprotect = requires {
        { game_data<G>::vmprotect } -> std::convertible_to<bool>;
        { game_data<G>::vmp_section_prefix } -> std::convertible_to<std::string_view>;
    };

    /// Satisfied when `game_data<G>` declares `origin_drm`: its executable is wrapped in EA's
    /// Origin DRM (`Activation.dll` or `Activation64.dll`), which decrypts the sections in place
    /// before the original entry point runs, so the signature scan is repeated until it settles.
    /// Set by hand per game; nothing detects the DRM at runtime. Other DRMs, such as VMProtect or
    /// ones that decrypt code on demand or check it for changes, work differently and need their
    /// own handling.
    template<typename G>
    concept HasOriginDrm = requires {
        { game_data<G>::origin_drm } -> std::convertible_to<bool>;
    };

    /// `game_data<G>::origin_drm`, or `false` when the game does not declare it.
    template<typename G>
    inline constexpr bool game_has_origin_drm = [] -> bool {
        if constexpr (HasOriginDrm<G>) {
            return game_data<G>::origin_drm;
        } else {
            return false;
        }
    }();

    /// Satisfied when `game_data<G>` provides `name`, `exe_name`, `scan_entries` and
    /// `ResolvedAddresses`, plus `vmp_section_prefix` whenever it declares `vmprotect`.
    ///
    /// `games::run` requires this of the game it is instantiated for, so a `game_data` that lacks a
    /// member fails at the game's entry point. A `vmprotect` declared without its section prefix
    /// fails here too, rather than silently reading as not packed.
    template<typename G>
    concept ValidGameData = requires {
        { game_data<G>::name } -> std::convertible_to<std::string_view>;
        { game_data<G>::exe_name } -> std::convertible_to<std::string_view>;
        { game_data<G>::scan_entries };
        typename game_data<G>::ResolvedAddresses;
    } && (!requires { game_data<G>::vmprotect; } || HasVmprotect<G>);

    /// `game_data<G>::vmprotect`, or `false` when the game does not declare it.
    template<typename G>
    inline constexpr bool game_is_vmprotect = [] -> bool {
        if constexpr (HasVmprotect<G>) {
            return game_data<G>::vmprotect;
        } else {
            return false;
        }
    }();
} // namespace games
