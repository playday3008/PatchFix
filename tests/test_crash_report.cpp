#include <cstdint>

#include <array>
#include <string>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/arch.hpp"
#include "core/diagnostics/crash_report.hpp"
#include "core/diagnostics/patch_registry.hpp"

using diagnostics::FaultSummary;
namespace patch_registry = diagnostics::patch_registry;

TEST_CASE("Fault location names the module and offset when there is one", "[crash_report]") {
    std::array<char, 256> buf {};
    const FaultSummary    fault {
        .code          = EXCEPTION_ACCESS_VIOLATION,
        .address       = 0x1234,
        .module_name   = "ACC.exe",
        .module_offset = 0x234,
    };

    CHECK(std::string {diagnostics::format_fault_location(buf, fault)} ==
          "VEH: ACCESS_VIOLATION (0xC0000005) at ACC.exe+0x234");
}

TEST_CASE("Fault location without a module pads the address to pointer width", "[crash_report]") {
    std::array<char, 256> buf {};
    const FaultSummary    fault {
        .code    = EXCEPTION_INT_DIVIDE_BY_ZERO,
        .address = 0x1234,
    };

#ifdef PATCHFIX_ARCH_X86
    constexpr const char *expected = "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x00001234";
#elifdef PATCHFIX_ARCH_X64
    constexpr const char *expected = "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x0000000000001234";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr const char *expected = "VEH: INT_DIVIDE_BY_ZERO (0xC0000094) at 0x0000000000001234";
#else
#    error Unsupported architecture
#endif
    CHECK(std::string {diagnostics::format_fault_location(buf, fault)} == expected);
}

TEST_CASE("Fault registers pad each pointer to pointer width", "[crash_report]") {
    std::array<char, 256> buf {};
    const FaultSummary    fault {.ip = 0x10, .sp = 0x20, .fp = 0x30};

#ifdef PATCHFIX_ARCH_X86
    constexpr const char *expected = "VEH: IP=00000010 SP=00000020 FP=00000030";
#elifdef PATCHFIX_ARCH_X64
    constexpr const char *expected =
        "VEH: IP=0000000000000010 SP=0000000000000020 FP=0000000000000030";
#elifdef PATCHFIX_ARCH_ARM64
    constexpr const char *expected =
        "VEH: IP=0000000000000010 SP=0000000000000020 FP=0000000000000030";
#else
#    error Unsupported architecture
#endif
    CHECK(std::string {diagnostics::format_fault_registers(buf, fault)} == expected);
}

TEST_CASE("Fault lines are cut at the end of the buffer", "[crash_report]") {
    const FaultSummary fault {
        .code          = EXCEPTION_ACCESS_VIOLATION,
        .module_name   = "ACC.exe",
        .module_offset = 0x234,
    };

    std::array<char, 16> small {};
    const auto           location = diagnostics::format_fault_location(small, fault);
    CHECK(std::string {location} == "VEH: ACCESS_VIOL");
    CHECK(location.data() == small.data());
    CHECK(std::string {diagnostics::format_fault_registers(small, fault)} == "VEH: IP=00000000");

    CHECK(diagnostics::format_fault_location({}, fault).empty());
}

TEST_CASE("Hex bytes are uppercase pairs separated by spaces", "[crash_report]") {
    std::array<char, 64>                  buf {};
    constexpr std::array<std::uint8_t, 3> bytes {0x00, 0x0A, 0xFF};

    CHECK(std::string {diagnostics::format_hex(buf, bytes)} == "00 0A FF");
    CHECK(diagnostics::format_hex(buf, {}).empty());

    std::array<char, 4> small {};
    CHECK(std::string {diagnostics::format_hex(small, bytes)} == "00 0");
}

TEST_CASE("A patch containing the fault names its hook", "[crash_report]") {
    std::array<char, 256>             buf {};
    const patch_registry::Attribution match {
        .match = patch_registry::Match::contains,
        .entry = {.base      = 0x1000,
                  .size      = 5,
                  .type      = patch_registry::Type::mid_hook,
                  .hook_name = "FovScale"},
    };

    CHECK(std::string {diagnostics::format_patch_match(buf, match, 0x1002)} ==
          "VEH: >>> Address patched by hook 'FovScale' (mid_hook, 5 bytes at 0x1000)");
}

TEST_CASE("A nearby patch is named as a suspect with its distance", "[crash_report]") {
    std::array<char, 256>             buf {};
    const patch_registry::Attribution match {
        .match = patch_registry::Match::nearby,
        .entry = {.base      = 0x1000,
                  .size      = 5,
                  .type      = patch_registry::Type::byte_write,
                  .hook_name = "FPSUnlock"},
    };

    CHECK(
        std::string {diagnostics::format_patch_match(buf, match, 0x1010)} ==
        "VEH: >>> Suspect: address is 11 bytes from hook 'FPSUnlock' patch site (0x1000, 5 bytes)");
    CHECK(
        std::string {diagnostics::format_patch_match(buf, match, 0x0FF0)} ==
        "VEH: >>> Suspect: address is 16 bytes from hook 'FPSUnlock' patch site (0x1000, 5 bytes)");
}

TEST_CASE("A busy registry says attribution was skipped, no match says nothing", "[crash_report]") {
    std::array<char, 256> buf {};

    CHECK(std::string {diagnostics::format_patch_match(
              buf,
              {.match = patch_registry::Match::busy, .entry = {}},
              0x1000)} == "VEH: >>> Patch registry busy, attribution skipped");
    CHECK(diagnostics::format_patch_match(buf,
                                          {.match = patch_registry::Match::none, .entry = {}},
                                          0x1000)
              .empty());
}

TEST_CASE("attribute prefers a containing patch, then the nearest one", "[patch_registry]") {
    // Fake addresses: the registry only records them, it never reads them.
    constexpr std::uintptr_t base = 0x6F00'0000;
    patch_registry::add(base, 8, {}, "Contained", patch_registry::Type::byte_write);
    patch_registry::add(base + 0x100, 8, {}, "Later", patch_registry::Type::byte_write);

    const auto inside = patch_registry::attribute(base + 4);
    CHECK(inside.match == patch_registry::Match::contains);
    CHECK(std::string {inside.entry.hook_name} == "Contained");

    const auto after = patch_registry::attribute(base + 0x10);
    CHECK(after.match == patch_registry::Match::nearby);
    CHECK(std::string {after.entry.hook_name} == "Contained");

    const auto before = patch_registry::attribute(base + 0xF0);
    CHECK(before.match == patch_registry::Match::nearby);
    CHECK(std::string {before.entry.hook_name} == "Later");

    CHECK(patch_registry::attribute(base + 0x80, 16).match == patch_registry::Match::none);
}
