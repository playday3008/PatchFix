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
    struct Section {
        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        std::string    name;
        std::uintptr_t base {};
        std::uintptr_t size {};
        std::uint32_t  characteristics {};
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        [[nodiscard]] constexpr auto end() const -> std::uintptr_t { return base + size; }

        [[nodiscard]] constexpr auto is_executable() const -> bool {
            return (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        }

        [[nodiscard]] constexpr auto is_writable() const -> bool {
            return (characteristics & IMAGE_SCN_MEM_WRITE) != 0;
        }

        [[nodiscard]] constexpr auto contains(std::uintptr_t addr) const -> bool {
            return addr >= base && addr < end();
        }
    };

    auto sections(HMODULE hModule = nullptr) -> std::vector<Section>;
    auto find_section(HMODULE hModule, std::string_view name) -> std::optional<Section>;

    /// Translates an RVA to an offset into the raw file bytes of a PE32 or
    /// PE32+ image. An RVA equals its file offset only inside the headers, so
    /// one in the body of the image means walking the section table.
    /// Returns nullopt for a malformed image, an RVA in no section, or one that
    /// lands past the end of the file.
    auto rva_to_file_offset(std::span<const std::uint8_t> image, std::uint32_t rva)
        -> std::optional<std::size_t>;
} // namespace win32::pe
