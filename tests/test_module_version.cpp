#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/win32/module.hpp"

TEST_CASE("version_info reads the module's own version resource") {
    auto info = win32::module::version_info(nullptr);

    REQUIRE(info.has_value());
    if (info) {
        CHECK(info->internal_name == "PatchFix.Tests");
        CHECK(info->product_version == "1.2.3-test");
    }
}

TEST_CASE("version_info reports nothing for a handle that is no module") {
    CHECK_FALSE(win32::module::version_info(reinterpret_cast<HMODULE>(0x10)));
}
