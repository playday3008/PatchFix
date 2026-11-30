#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>

namespace win32::pe {
    /// A section of a mapped image. `base` is an absolute address and `size` the virtual size, so
    /// the range covers the section as mapped, not as stored.
    struct Section {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::string    name;               ///< Up to 8 characters, such as `.text`.
        std::uintptr_t base {};            ///< Module base plus the section's RVA.
        std::uintptr_t size {};            ///< `VirtualSize` from the section header.
        std::uint32_t  characteristics {}; ///< `IMAGE_SCN_*` flags from the section header.
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        /// One past the last byte of the section.
        [[nodiscard]] constexpr auto end() const -> std::uintptr_t { return base + size; }

        /// Whether the section is mapped executable (`IMAGE_SCN_MEM_EXECUTE`).
        [[nodiscard]] constexpr auto is_executable() const -> bool {
            return (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        }

        /// Whether the section is mapped writable (`IMAGE_SCN_MEM_WRITE`).
        [[nodiscard]] constexpr auto is_writable() const -> bool {
            return (characteristics & IMAGE_SCN_MEM_WRITE) != 0;
        }

        /// Whether `addr` lies in `[base, end())`.
        [[nodiscard]] constexpr auto contains(std::uintptr_t addr) const -> bool {
            return addr >= base && addr < end();
        }
    };

    /// Section table of the mapped module `hModule`; `nullptr` means the process executable. Empty
    /// if the DOS or NT signature in the in-memory headers is wrong.
    auto sections(HMODULE hModule = nullptr) -> std::vector<Section>;
    /// First section of `hModule` whose name equals `name` exactly, or `std::nullopt`. `nullptr`
    /// means the process executable, as for `sections()`.
    auto find_section(HMODULE hModule, std::string_view name) -> std::optional<Section>;

    /// Translates an RVA to an offset into the raw file bytes of a PE32 or PE32+ image through the
    /// section that contains it, sized by the larger of its virtual and raw sizes. Returns
    /// `std::nullopt` for a malformed image, an RVA in no section (header RVAs included), or one
    /// that lands past the end of the file.
    auto rva_to_file_offset(std::span<const std::uint8_t> image, std::uint32_t rva)
        -> std::optional<std::size_t>;
} // namespace win32::pe
