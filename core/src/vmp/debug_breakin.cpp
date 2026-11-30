#include "core/vmp/debug_breakin.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <string_view>
#include <vector>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/arch.hpp"
#include "core/mem/write.hpp"
#include "core/win32/module.hpp"
#include "core/win32/pe.hpp"

namespace vmp::debug_breakin {
    namespace {
#if defined(PATCHFIX_ARCH_X86) || defined(PATCHFIX_ARCH_X64)
        // VMProtect's hook installer always overwrites exactly five bytes with
        // a jmp rel32, however many instruction bytes it relocated into its
        // trampoline first, so five is the full extent of the patch. Comparing
        // further risks calling a legitimate difference a patch.
        constexpr std::uint8_t k_prologue_bytes = 5;
#elifdef PATCHFIX_ARCH_ARM64
#    warning DbgUiRemoteBreakin restore is not implemented for ARM64
        // How VMProtect patches this function on ARM64, if at all, is unknown;
        // the largest std::uint8_t is used to indicate that the restore function is unavailable.
        constexpr std::uint8_t k_prologue_bytes = std::numeric_limits<std::uint8_t>::max();
#else
#    error Unsupported architecture
#endif

        auto read_file(const std::filesystem::path &path) -> std::vector<std::uint8_t> {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return {};
            }
            return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        }

    } // namespace

    auto state_name(State state) -> std::string_view {
        switch (state) {
            case State::clean:
                return "clean";
            case State::restored:
                return "restored";
            case State::patched:
                return "patched";
            case State::unavailable:
            default:
                return "unavailable";
        }
    }

    auto restore() -> State {
        if constexpr (k_prologue_bytes == std::numeric_limits<decltype(k_prologue_bytes)>::max()) {
            return State::unavailable;
        }
        auto *ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll == nullptr) {
            return State::unavailable;
        }

        // The mapped export table still resolves even with the function patched:
        // a hook rewrites the code, not the directory that points at it.
        auto *live = GetProcAddress(ntdll, "DbgUiRemoteBreakin");
        if (live == nullptr) {
            return State::unavailable;
        }
        auto addr = reinterpret_cast<std::uintptr_t>(live);
        auto rva  = static_cast<std::uint32_t>(addr - reinterpret_cast<std::uintptr_t>(ntdll));

        auto image = read_file(win32::module::path(ntdll));
        if (image.empty()) {
            return State::unavailable;
        }

        auto offset = win32::pe::rva_to_file_offset(image, rva);
        if (!offset || *offset + k_prologue_bytes > image.size()) {
            return State::unavailable;
        }

        std::array<std::uint8_t, k_prologue_bytes> original {};
        std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(*offset),
                    k_prologue_bytes,
                    original.begin());

        const auto *current = reinterpret_cast<const std::uint8_t *>(addr);
        if (std::equal(original.begin(), original.end(), current)) {
            logger::get()->trace("[VMP] DbgUiRemoteBreakin is unpatched");
            return State::clean;
        }

        logger::get()->info("[VMP] DbgUiRemoteBreakin patched at 0x{:X}, restoring", addr);
        if (!mem::write(addr, original.data(), original.size())) {
            logger::get()->warn("[VMP] Could not restore DbgUiRemoteBreakin");
            return State::patched;
        }

        return State::restored;
    }
} // namespace vmp::debug_breakin
