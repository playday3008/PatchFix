#include <array>
#include <string>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/arch.hpp"
#include "core/diagnostics/crash_report.hpp"

using diagnostics::FaultSummary;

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
