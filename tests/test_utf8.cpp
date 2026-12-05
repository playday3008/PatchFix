#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/win32/utf8.hpp"

TEST_CASE("utf8::from_wide converts two-byte text and trims to the written size", "[utf8]") {
    CHECK(win32::utf8::from_wide(L"Тест") == std::string {"\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82"});
}

TEST_CASE("utf8::from_wide converts three-byte text at the per-unit bound", "[utf8]") {
    CHECK(win32::utf8::from_wide(L"テスト") ==
          std::string {"\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88"});
}

TEST_CASE("utf8::from_wide converts a surrogate pair to four bytes", "[utf8]") {
    CHECK(win32::utf8::from_wide(L"\U0001F600") == std::string {"\xF0\x9F\x98\x80"});
}

TEST_CASE("utf8::from_wide replaces a lone surrogate with U+FFFD", "[utf8]") {
    CHECK(win32::utf8::from_wide(L"\xD800") == std::string {"\xEF\xBF\xBD"});
}

TEST_CASE("utf8::from_wide returns an empty string for empty input", "[utf8]") {
    CHECK(win32::utf8::from_wide(L"").empty());
}
