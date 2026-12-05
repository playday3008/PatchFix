#include "core/win32/pe.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <Windows.h>

#include "core/mem/lifetime.hpp"

namespace win32::pe {
    namespace {
        // The file header and section table sit at the same offsets in PE32 and
        // PE32+; only the optional header between them differs in layout.
        static_assert(offsetof(IMAGE_NT_HEADERS32, FileHeader) ==
                      offsetof(IMAGE_NT_HEADERS64, FileHeader));
        static_assert(offsetof(IMAGE_NT_HEADERS32, OptionalHeader) ==
                      offsetof(IMAGE_NT_HEADERS64, OptionalHeader));

        template<typename T>
            requires std::is_trivially_copyable_v<T>
        auto read_at(std::span<const std::uint8_t> buf, std::size_t offset) -> std::optional<T> {
            if (offset > buf.size() || buf.size() - offset < sizeof(T)) {
                return std::nullopt;
            }
            std::array<std::uint8_t, sizeof(T)> raw {};
            std::ranges::copy(buf.subspan(offset, sizeof(T)), raw.begin());
            return std::bit_cast<T>(raw);
        }
    } // namespace

    auto sections(HMODULE hModule) -> std::vector<Section> {
        auto base = reinterpret_cast<std::uintptr_t>(
            hModule != nullptr ? hModule : GetModuleHandleA(nullptr));

        const auto *dos = mem::start_lifetime_as<const IMAGE_DOS_HEADER>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
            return {};
        }
        const auto *nt = mem::start_lifetime_as<const IMAGE_NT_HEADERS>(
            base + static_cast<std::uintptr_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return {};
        }

        const auto headers =
            mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(IMAGE_FIRST_SECTION(nt),
                                                               nt->FileHeader.NumberOfSections);

        std::vector<Section> result;
        result.reserve(headers.size());

        for (const auto &sec : headers) {
            // Null-padded to 8 bytes, with no terminator when the name fills them.
            const auto raw_name = std::span {sec.Name};
            auto       name     = std::string(raw_name.begin(), std::ranges::find(raw_name, 0));

            result.push_back({
                .name            = std::move(name),
                .base            = base + sec.VirtualAddress,
                .size            = sec.Misc.VirtualSize,
                .characteristics = sec.Characteristics,
            });
        }
        return result;
    }

    auto find_section(HMODULE hModule, std::string_view name) -> std::optional<Section> {
        for (auto &sec : sections(hModule)) {
            if (sec.name == name) {
                return sec;
            }
        }
        return std::nullopt;
    }

    auto rva_to_file_offset(std::span<const std::uint8_t> image, std::uint32_t rva)
        -> std::optional<std::size_t> {
        auto dos = read_at<IMAGE_DOS_HEADER>(image, 0);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0) {
            return std::nullopt;
        }
        const auto nt        = static_cast<std::size_t>(dos->e_lfanew);
        auto       signature = read_at<DWORD>(image, nt);
        auto       file =
            read_at<IMAGE_FILE_HEADER>(image, nt + offsetof(IMAGE_NT_HEADERS32, FileHeader));
        if (!signature || *signature != IMAGE_NT_SIGNATURE || !file) {
            return std::nullopt;
        }

        const auto table =
            nt + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) + file->SizeOfOptionalHeader;
        for (std::size_t i = 0; i < file->NumberOfSections; ++i) {
            auto sec =
                read_at<IMAGE_SECTION_HEADER>(image, table + (i * sizeof(IMAGE_SECTION_HEADER)));
            if (!sec) {
                return std::nullopt;
            }
            // A section's mapped size can exceed what the file holds, and the
            // reverse happens when raw data is padded out to alignment.
            const auto span = std::max(sec->Misc.VirtualSize, sec->SizeOfRawData);
            if (rva < sec->VirtualAddress || rva - sec->VirtualAddress >= span) {
                continue;
            }
            // Widened so a crafted PointerToRawData cannot wrap a 32-bit size_t.
            const auto offset = std::uint64_t {sec->PointerToRawData} + (rva - sec->VirtualAddress);
            if (offset >= image.size()) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(offset);
        }
        return std::nullopt;
    }
} // namespace win32::pe
